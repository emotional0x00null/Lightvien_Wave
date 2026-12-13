# PNG image viewing

Double-click a `.png` file in Files to open it in PNG Image Viewer. The viewer
checks the PNG chunk CRCs, inflates the IDAT stream without zlib, reverses the
PNG row filters, composites transparency over white, and scales the image to
fit the window.

Supported images are non-interlaced, 8-bit grayscale, grayscale with alpha,
RGB, RGBA, and indexed color (with palette transparency). The current reader
caps images at 800×600 pixels and compressed files at CandleFS's 48 KiB per
file limit. Other bit depths, interlaced PNGs, and larger files are reported
as unsupported.
