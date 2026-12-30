#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Generate synthetic DICOM test data for the Aeskulap rewrite test suite.

Produces a small but representative corpus so the rewritten loader/render/network
code can be exercised without any real patient data:

  <out>/ct/            uncompressed CT series   (explicit VR little endian)
  <out>/mr/            uncompressed MR series
  <out>/ct_rle/        the CT series, RLE baseline encoded   (dcmdrle)
  <out>/ct_jpeg/       the CT series, JPEG lossless          (dcmcjpeg)
  <out>/ct_jpeg_lossy/ the CT series, JPEG near-lossless     (dcmcjpeg --near-lossless)
  <out>/multiframe/    a single multi-frame CT instance
  <out>/dicomdir/      patient/study/series layout + a generated DICOMDIR
  <out>/manifest.json  machine-readable index of everything produced

The phantom is deliberately simple but *checkable*: a linear gradient plus a
bright circle and a dark square, so window/level adjustments and the value
picker have deterministic, known pixel values to land on.

Requires: python3-pydicom, numpy, and the DCMTK command-line tools
(dcmdrle, dcmcjpeg, dcmgpdir). Usage:

    python3 generate_testdata.py [output-dir]

The default output dir is ./testdata relative to the current directory.
"""

import argparse
import json
import os
import shutil
import subprocess
import sys

import numpy as np
import pydicom
from pydicom.dataset import Dataset, FileMetaDataset
from pydicom.uid import ExplicitVRLittleEndian, generate_uid

# --- SOP class UIDs ---------------------------------------------------------
CT_IMAGE_STORAGE = "1.2.840.10008.5.1.4.1.1.2"
MR_IMAGE_STORAGE = "1.2.840.10008.5.1.4.1.1.4"

# --- Fixed identities so tests can assert on them ---------------------------
PATIENT_NAME = "Phantom^Test"
PATIENT_ID = "TEST0001"
PATIENT_BIRTHDATE = "19700101"
PATIENT_SEX = "O"
STUDY_DATE = "20240115"
STUDY_TIME = "101500"
STUDY_DESCRIPTION_CT = "CT PHANTOM STUDY"
STUDY_DESCRIPTION_MR = "MR PHANTOM STUDY"
ACCESSION_CT = "ACC-CT-0001"
ACCESSION_MR = "ACC-MR-0001"
REFERRING_PHYSICIAN = "Refer^Radiologist"

ROWS = 128
COLS = 128
BITS_ALLOCATED = 16
BITS_STORED = 12
HIGH_BIT = 11
MAX_PIXEL = (1 << BITS_STORED) - 1  # 4095


def make_root_uid():
    """A stable-ish root for generated instance/series/study UIDs."""
    return generate_uid()


def phantom_frame(index, n_frames):
    """Build a checkable 16-bit phantom frame.

    Layout (ROWS x COLS):
      - background:            0
      - horizontal gradient:   0 .. 2000 across x (scaled to MAX_PIXEL)
      - bright circle:         MAX_PIXEL  (center-left)
      - dark square:           100        (center-right)
    `index` shifts the gradient so consecutive frames differ (multiframe/walk).
    """
    y, x = np.mgrid[0:ROWS, 0:COLS]
    grad = (x * (2000.0 / COLS) + index * 50).astype(np.float64)
    img = np.clip(grad, 0, MAX_PIXEL).astype(np.uint16)

    # bright circle
    cy, cx = ROWS // 3, COLS // 3
    r = min(ROWS, COLS) // 6
    circle = (y - cy) ** 2 + (x - cx) ** 2 <= r ** 2
    img[circle] = MAX_PIXEL

    # dark square
    sy, sx = ROWS // 2, (COLS * 2) // 3
    s = min(ROWS, COLS) // 8
    square = (
        (y >= sy - s) & (y <= sy + s) & (x >= sx - s) & (x <= sx + s)
    )
    img[square] = 100

    return img


def base_dataset(sop_class_uid, series_uid, study_uid, instance_number,
                 modality, study_description, accession, rows=ROWS, cols=COLS):
    """A FileDataset-ready base with the common patient/study/series tags."""
    ds = Dataset()
    ds.file_meta = FileMetaDataset()
    ds.file_meta.MediaStorageSOPClassUID = sop_class_uid
    ds.file_meta.MediaStorageSOPInstanceUID = make_root_uid()
    ds.file_meta.ImplementationClassUID = "1.2.826.0.1.3680043.9.9.279.1"
    ds.file_meta.ImplementationVersionName = "AESKULAP-TEST"

    ds.SOPClassUID = sop_class_uid
    ds.SOPInstanceUID = ds.file_meta.MediaStorageSOPInstanceUID
    ds.StudyInstanceUID = study_uid
    ds.SeriesInstanceUID = series_uid
    ds.FrameOfReferenceUID = make_root_uid()

    ds.PatientName = PATIENT_NAME
    ds.PatientID = PATIENT_ID
    ds.PatientBirthDate = PATIENT_BIRTHDATE
    ds.PatientSex = PATIENT_SEX

    ds.StudyDate = STUDY_DATE
    ds.StudyTime = STUDY_TIME
    ds.StudyDescription = study_description
    ds.AccessionNumber = accession
    ds.ReferringPhysicianName = REFERRING_PHYSICIAN
    ds.StudyID = "1"

    ds.Modality = modality
    ds.Manufacturer = "Aeskulap Test"
    ds.SeriesNumber = 1
    ds.InstanceNumber = instance_number
    ds.AcquisitionNumber = 1
    ds.ImageOrientationPatient = [1, 0, 0, 0, 1, 0]
    ds.ImagePositionPatient = [0, 0, instance_number * 5.0]
    ds.SliceLocation = instance_number * 5.0
    ds.SliceThickness = 5.0
    ds.KVP = 120
    ds.ConvolutionKernel = "STANDARD"

    ds.Rows = rows
    ds.Columns = cols
    ds.SamplesPerPixel = 1
    ds.PhotometricInterpretation = "MONOCHROME2"
    ds.BitsAllocated = BITS_ALLOCATED
    ds.BitsStored = BITS_STORED
    ds.HighBit = HIGH_BIT
    ds.PixelRepresentation = 0  # unsigned
    ds.RescaleIntercept = -1024
    ds.RescaleSlope = 1
    ds.WindowCenter = 2048
    ds.WindowWidth = 4096
    ds.NumberOfFrames = 1
    return ds


def write_uncompressed_series(out_dir, prefix, n_instances, modality,
                              sop_class, study_description, accession):
    """Write an uncompressed CT/MR series; returns the list of file paths."""
    os.makedirs(out_dir, exist_ok=True)
    study_uid = make_root_uid()
    series_uid = make_root_uid()
    paths = []
    for i in range(1, n_instances + 1):
        ds = base_dataset(sop_class, series_uid, study_uid, i, modality,
                          study_description, accession)
        ds.file_meta.TransferSyntaxUID = ExplicitVRLittleEndian
        ds.BitsAllocated = BITS_ALLOCATED
        ds.is_little_endian = True
        ds.is_implicit_VR = False
        ds.PixelData = phantom_frame(i, n_instances).tobytes()

        # Force a valid FileMetaInformation version + group length for DCMTK.
        ds.file_meta.FileMetaInformationVersion = b"\x00\x01"
        ds.file_meta.FileMetaInformationGroupLength = 0  # pydicom recalculates

        path = os.path.join(out_dir, f"{prefix}_{i:03d}.dcm")
        pydicom.dcmwrite(path, ds, write_like_original=False)
        paths.append(path)
    return paths


def make_multiframe(out_dir):
    """Write a single multi-frame CT instance (NumberOfFrames > 1)."""
    os.makedirs(out_dir, exist_ok=True)
    study_uid = make_root_uid()
    series_uid = make_root_uid()
    n = 8
    ds = base_dataset(CT_IMAGE_STORAGE, series_uid, study_uid, 1, "CT",
                      STUDY_DESCRIPTION_CT, ACCESSION_CT)
    ds.file_meta.TransferSyntaxUID = ExplicitVRLittleEndian
    ds.NumberOfFrames = n
    ds.is_little_endian = True
    ds.is_implicit_VR = False
    frames = b"".join(phantom_frame(i, n).tobytes() for i in range(1, n + 1))
    ds.PixelData = frames
    ds.file_meta.FileMetaInformationVersion = b"\x00\x01"
    path = os.path.join(out_dir, "multiframe_001.dcm")
    pydicom.dcmwrite(path, ds, write_like_original=False)
    return [path]


def run_dcmtk(args, cwd=None):
    """Run a DCMTK tool, raising on failure (with stderr for diagnosis)."""
    proc = subprocess.run(args, capture_output=True, text=True, cwd=cwd)
    if proc.returncode != 0:
        raise RuntimeError(
            f"{' '.join(args)} failed ({proc.returncode}):\n{proc.stderr}"
        )
    return proc


def encode_flavors(src_paths, rle_dir, jpeg_dir, jpeg_lossy_dir):
    """Produce RLE / JPEG-lossless / JPEG-near-lossless copies of a series."""
    produced = {"rle": [], "jpeg": [], "jpeg_lossy": []}

    for src in src_paths:
        name = os.path.basename(src)

        if rle_dir is not None:
            os.makedirs(rle_dir, exist_ok=True)
            dst = os.path.join(rle_dir, name)
            # dcmcrle = RLE *encoder* (RLELossless, 1.2.840.10008.1.2.5).
            run_dcmtk(["dcmcrle", src, dst])
            produced["rle"].append(dst)

        if jpeg_dir is not None:
            os.makedirs(jpeg_dir, exist_ok=True)
            dst = os.path.join(jpeg_dir, name)
            # Process 14 lossless (1.2.840.10008.1.2.4.70).
            run_dcmtk(["dcmcjpeg", "--encode-lossless", src, dst])
            produced["jpeg"].append(dst)

        if jpeg_lossy_dir is not None:
            os.makedirs(jpeg_lossy_dir, exist_ok=True)
            dst = os.path.join(jpeg_lossy_dir, name)
            # Process 2+4 extended lossy (1.2.840.10008.1.2.4.51).
            run_dcmtk(["dcmcjpeg", "--encode-extended", "--quality", "90",
                       src, dst])
            produced["jpeg_lossy"].append(dst)

    return produced


def build_dicomdir(out_dir, series_paths):
    """Build a DICOMDIR plus its referenced image files.

    DCMTK's dcmgpdir enforces the DICOM media *directory* naming rules: every
    referenced file name is a DIRFILE — at most 8 characters, no extension, no
    dots — and at most 8 such components deep. We therefore copy the series
    into a flat directory using unique DIRFILE names (CT000001, MR000001, …)
    and hand those files to dcmgpdir directly. The DICOMDIR itself still keeps
    the full PATIENT/STUDY/SERIES/IMAGE record hierarchy (derived from the
    files' tags); only the file references are flat, which is a good test of a
    loader that walks the record tree and resolves ReferencedFileID.
    """
    hier_root = os.path.join(out_dir, "dicomdir")
    if os.path.exists(hier_root):
        shutil.rmtree(hier_root)
    os.makedirs(hier_root)

    # Assign a unique DIRFILE name (<= 8 chars, no dot) to every image.
    dirfile_paths = []
    dirfile_names = []
    counters = {}
    for path in series_paths:
        ds = pydicom.dcmread(path, stop_before_pixels=True)
        modality = str(ds.get("Modality", "IM"))[:2].upper().ljust(2, "X")
        n = counters.get(modality, 0) + 1
        counters[modality] = n
        dirfile_name = f"{modality}{n:06d}"[:8]
        dst = os.path.join(hier_root, dirfile_name)
        shutil.copy2(path, dst)
        dirfile_paths.append(dst)
        dirfile_names.append(dirfile_name)

    # dcmgpdir validates the *whole* argument path against the DIRFILE rules,
    # so it must be run with cwd set to the target dir and given bare names.
    dicomdir_path = os.path.join(hier_root, "DICOMDIR")
    run_dcmtk(["dcmgpdir", "--output-file", "DICOMDIR"] + dirfile_names,
              cwd=hier_root)
    if not os.path.exists(dicomdir_path):
        raise RuntimeError("dcmgpdir ran but produced no DICOMDIR")
    return dicomdir_path


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("outdir", nargs="?", default="testdata",
                    help="output directory (default: ./testdata)")
    ap.add_argument("--ct-instances", type=int, default=6)
    ap.add_argument("--mr-instances", type=int, default=3)
    ap.add_argument("--skip-compressed", action="store_true",
                    help="skip RLE/JPEG flavors (faster, no DCMTK needed)")
    ap.add_argument("--skip-dicomdir", action="store_true")
    args = ap.parse_args()

    out = os.path.abspath(args.outdir)
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(out)

    manifest = {"output_dir": out, "series": {}}

    # Uncompressed CT + MR series.
    ct_paths = write_uncompressed_series(
        os.path.join(out, "ct"), "ct", args.ct_instances, "CT",
        CT_IMAGE_STORAGE, STUDY_DESCRIPTION_CT, ACCESSION_CT)
    mr_paths = write_uncompressed_series(
        os.path.join(out, "mr"), "mr", args.mr_instances, "MR",
        MR_IMAGE_STORAGE, STUDY_DESCRIPTION_MR, ACCESSION_MR)
    manifest["series"]["ct"] = ct_paths
    manifest["series"]["mr"] = mr_paths

    # Multi-frame.
    mf_paths = make_multiframe(os.path.join(out, "multiframe"))
    manifest["series"]["multiframe"] = mf_paths

    # Compressed flavors of the CT series.
    if not args.skip_compressed:
        flavors = encode_flavors(
            ct_paths,
            os.path.join(out, "ct_rle"),
            os.path.join(out, "ct_jpeg"),
            os.path.join(out, "ct_jpeg_lossy"),
        )
        manifest["series"]["ct_rle"] = flavors["rle"]
        manifest["series"]["ct_jpeg"] = flavors["jpeg"]
        manifest["series"]["ct_jpeg_lossy"] = flavors["jpeg_lossy"]

    # DICOMDIR over the uncompressed CT + MR series.
    if not args.skip_dicomdir:
        try:
            dicomdir = build_dicomdir(out, ct_paths + mr_paths)
            manifest["dicomdir"] = dicomdir
        except RuntimeError as exc:
            print(f"WARNING: DICOMDIR generation failed: {exc}", file=sys.stderr)
            manifest["dicomdir"] = None

    manifest_path = os.path.join(out, "manifest.json")
    with open(manifest_path, "w") as fh:
        json.dump(manifest, fh, indent=2)

    total = sum(len(v) for v in manifest["series"].values())
    print(f"Wrote {total} DICOM files under {out}")
    print(f"Manifest: {manifest_path}")
    for key, paths in manifest["series"].items():
        print(f"  {key:16s} {len(paths):3d} files")
    if manifest.get("dicomdir"):
        print(f"  DICOMDIR: {manifest['dicomdir']}")


if __name__ == "__main__":
    main()