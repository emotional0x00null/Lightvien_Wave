# MP4 reader

The Files app routes `.mp4` files to the MP4 Viewer. The current implementation
parses ISO Base Media File Format box boundaries and displays the movie duration,
up to four track handlers and sample-entry codec labels, and video dimensions
when available. It requires `ftyp` and `moov` boxes.

This is a **container metadata reader**, not an H.264/AAC player. It does not
extract or decode media samples, synchronize audio/video, or render frames and
audio. H.264 video and AAC audio require software decoders and a playback/audio
pipeline, which are not present in LightOS yet.

The current CandleFS/VFS stores at most 48 KiB per file. As a result, typical
MP4 videos cannot currently be stored in or opened from the in-system Files app.
Supporting ordinary video files also requires a streaming/block-based file API
and a larger storage path, beyond this metadata parser.
