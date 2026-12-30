# Aeskulap sample data

Real, de-identified chest CT slices for demos and manual smoke tests —
including the study shown in the README screenshot (`docs/screenshot.png`).

## Contents

- `DICOMDIR` — generated with DCMTK `dcmgpdir --invent`; open it with
  *Open DICOMDIR…* (or pass it on the command line) to load the whole
  study as one series (study list, filmstrip, walk-through, tiling).
- `CT000001` … `CT000006` — the six referenced image files (DIRFILE
  names, as required for DICOMDIR references). Mapping:
  `CT00000N` = InstanceNumber `30+N`.

The image files are **byte-identical copies** of the published files
(verified by checksum); only their file names were changed to DIRFILE
form. The `--invent` option of `dcmgpdir` invents the two type-1
attributes missing from the de-identified source (`StudyTime`,
`StudyID`) *inside the generated DICOMDIR only* — the image files are
untouched.

## Source

LIDC-IDRI — Lung Image Database Consortium image collection, The Cancer
Imaging Archive: <https://www.cancerimagingarchive.net/collection/lidc-idri/>
DOI: <https://doi.org/10.7937/K9/TCIA.2015.7O02S9CY>. Retrieved from the
NCI Imaging Data Commons public bucket (`idc-open-data`).

- Patient: `LIDC-IDRI-0001` (de-identified by the collection)
- StudyInstanceUID: `1.3.6.1.4.1.14519.5.2.1.6279.6001.298806137288633453246975630178`
- SeriesInstanceUID: `1.3.6.1.4.1.14519.5.2.1.6279.6001.179049373636438705059720603192`
- Six consecutive axial slices, InstanceNumber 31–36
  (SliceLocation −85.0 … −97.5 mm), 512×512, 16-bit signed,
  uncompressed (Explicit VR Little Endian), GE LightSpeed Plus

## License

LIDC-IDRI is licensed under Creative Commons Attribution 3.0 Unported
(<https://creativecommons.org/licenses/by/3.0/us/>). Attribution:
"Lung Image Database Consortium image collection (LIDC-IDRI)" — see the
TCIA collection page for the full citation (Armato et al., *Medical
Physics* 38(2), 2011, and the TCIA DOI above).

The synthetic corpus produced by `tests/generate_testdata.py` is a
separate thing (generated phantoms, no patient data); this directory
exists for real-data demos only and is not installed by the package.