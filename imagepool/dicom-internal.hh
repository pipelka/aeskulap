// SPDX-License-Identifier: GPL-2.0-or-later
// Module-internal helpers shared between pool.cc and network.cc.
//
// NOT part of the frozen public API: this header may change without notice.
// It exists because the frozen Instance API deliberately hides the DCMTK
// types, while Network::store() needs access to the DcmFileFormat backing an
// instance (to C-STORE it) and Network::fetch() needs to assemble Study
// metadata from received datasets.

#pragma once

class DcmFileFormat;
class DcmItem;

namespace Aeskulap {

class Instance;
class Study;

namespace internal {

/// Borrowed pointer to the DcmFileFormat backing an instance. Valid as long
/// as the instance lives. nullptr for instances without a backing fileformat
/// (should not happen; both Instance factories require one).
DcmFileFormat* instanceFileFormat(const Instance& instance);

/// Fill study-level metadata (patient/study identifiers, provenance) from a
/// DICOM dataset or directory record (both derive from DcmItem). Only tags
/// that are present are set; existing Study fields are not cleared.
void fillStudyFromDataset(DcmItem* dataset, Study& study);

}  // namespace internal
}  // namespace Aeskulap
