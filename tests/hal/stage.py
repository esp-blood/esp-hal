"""Exercise both ABI shapes against the same driver source on the host."""
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "tools"))
from bare import MMIO, stage

abi = ("esp32s3_hal", "esp32s3_", MMIO)
work = Path(sys.argv[1])
header = work / "regular/esp32s3_hal.h"
source = root / "esp-hal/esp32s3"
stage(source, work / "staged", header, work / "native.h", *abi)

# A wider argument or a dropped public declaration must fail before codegen.
prototype = next(s for s in header.read_text().splitlines() if " esp32s3_gpio_read(" in s)
for replacement in ("", prototype.replace("int32_t pin", "int64_t pin")):
    bad = work / "bad.h"
    bad.write_text(header.read_text().replace(prototype, replacement))
    try:
        stage(source, work / "invalid", bad, work / "invalid.h", *abi)
    except SystemExit as error:
        if not str(error).startswith("native ABI: "):
            raise
    else:
        sys.exit("Unexpected native ABI accepted")
print("Rejected a missing declaration and a non-32-bit argument")
