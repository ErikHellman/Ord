# PDFium

Ord shows PDFs with [PDFium](https://pdfium.googlesource.com/pdfium/), the PDF engine of Chromium
(BSD and Apache 2.0). It loads at the first PDF. Without it, all else works.

- The headers in `include` and the licenses in `licenses` come unchanged from the release
  `chromium/8244` of https://github.com/bblanchon/pdfium-binaries, which builds PDFium without
  JavaScript and without XFA forms.
- The library is not in this repository. `tools/get-pdfium` gets it from that release, checks its
  SHA-256, and puts it in `lib`. The build copies it to the private folder of Ord.
