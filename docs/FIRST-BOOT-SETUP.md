# First-boot setup

On a blank CandleFS image, LightOS opens a green setup wizard before the
startup animation and login screen. It reports the CPU vendor, memory, active
framebuffer dimensions, and ATA disk status. The user can select Turkish
(TR-Q) or English (US); LightOS then chooses a desktop profile from available
memory and display size.

The setup record is written to `/System/setup.cfg` on the LightOS image. On
later boots, LightOS restores the language and recalculates the visual profile
from the current machine. Compact hardware gets the simple Luna background,
balanced hardware gets the static Forest background, and enhanced hardware
gets the animated Rain background. The Rain effect also reduces its particle
count on the balanced profile.

Without a writable ATA disk, setup continues for the current boot and appears
again on the next boot because the setup record cannot be persisted.
