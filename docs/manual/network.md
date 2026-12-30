# Network (DICOM SCU)

Aeskulap acts as a DICOM **SCU** (service class user): it talks to archive
nodes (PACS) over the DICOM protocol. Everything network-related starts in
**Preferences → Servers** (<kbd>Ctrl</kbd>+<kbd>P</kbd>).

## Configuring servers

Each server entry has:

| Field | Meaning |
| --- | --- |
| Name | human-readable label (list box) |
| Hostname | host name or IP address |
| AE title | remote application entity title |
| Port | DICOM port (default 104) |
| Group | optional group label for organising servers |
| Lossy | offer lossy JPEG transfer syntaxes |
| Relational | use relational (advanced) query matching |

Add entries with **Add**, remove with **Remove**. **Test connection** runs a
C-ECHO against the selected server and reports success/failure — do this
first when setting up a new node.

## Local DICOM entity

Preferences → *Local DICOM entity* configures **your** side of the
conversation:

- **AE title** — your application entity title.
- **Port** — the TCP port Aeskulap listens on for incoming C-MOVE
  reception.
- **Encoding** — the specific character set used for strings.

The listener is what receives studies you fetch; see the limitation below.

## Querying an archive (C-FIND)

The query panel (left side) filters:

- Patient name, Patient ID, Accession number
- Modality, Study description
- Study date from / to (`YYYYMMDD`)

Pick a server in the **Server** combo and press **Search**. Matching studies
appear in the study browser (switch back with **Local studies**). Leave
filters blank for "no restriction": unset keys are sent empty (= match all),
except PatientName, which is sent as `*` because some PACS require it to be
present. `StudyDate` is never sent as `*` (some servers crash on it — see
below).

!!! note
    The bundled test PACS `dcmqrscp` (DCMTK) has quirks: it crashes on
    `StudyDate="*"` matching keys and on bare TCP probes. Query it with
    concrete or empty date filters, and prefer its default fork mode.

## Fetching a study (C-MOVE)

Select a query result and press **Fetch** (button below the study tree) —
clicking a query result row fetches it directly. Aeskulap
sends C-MOVE to the server with your local AE title/port as the destination;
the server pushes the instances to your listener, which assembles them into a
study with a progress dialog.

!!! warning
    **C-MOVE reception is memory-only** (as in the legacy viewer): fetched
    studies live in the process until quit or removed — very large studies
    cost RAM. There is no disk spooling.

## Pushing a study (C-STORE)

Select a locally loaded study and press **Store** (button below the study
tree).
Aeskulap presents it to the selected server as a C-STORE SCP peer; the server
acks each instance.

## Connection troubleshooting

- **C-ECHO fails**: check host/port reachability (firewall!), AE titles on
  both sides, and that the remote actually listens on that port.
- **C-MOVE delivers nothing**: verify the local port is free and reachable
  from the server (the server initiates the connection *to you*), and that
  your AE title matches what you configured remotely.
- **Query returns nothing but the archive has data**: try fewer filters;
  some servers match dates/IDs more strictly than others.

See also [Troubleshooting](troubleshooting.md).