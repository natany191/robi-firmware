"""Add Robi's clock, faces and wake phrase to a xiaozhi-esp32 v2.8.1 checkout."""
import json, shutil, sys
from pathlib import Path

here = Path(__file__).resolve().parent
src = Path(sys.argv[1])
board = src / "main/boards/spotpear/sp-esp32-s3-1.28-box"


def replace_once(path, old, new):
    text = path.read_text(encoding="utf-8")
    if text.count(old) != 1:
        sys.exit(f"Unexpected source in {path}")
    path.write_text(text.replace(old, new), encoding="utf-8")


for item in (here / "board").iterdir():
    shutil.copy(item, board)
shutil.copy(here / "robi_assets.bin", src / "main")
shutil.copy(here / "wake_defaults.json", board)

code = board / "sp-esp32-s3-1.28-box.cc"
replace_once(code, '#include "power_manager.h"\n',
             '#include "power_manager.h"\n#include "robi_info.h"\n#include <cstring>\n#include <ctime>\n')
pad = "        lv_obj_set_style_pad_right(status_bar_, LV_HOR_RES * 0.33, 0);\n"
replace_once(code, pad + "    }\n",
             pad + "        lv_obj_add_flag(battery_label_, LV_OBJ_FLAG_HIDDEN);\n"
             "        info_.Create(lv_screen_active());\n    }\n"
             + (here / "overrides.inc").read_text(encoding="utf-8"))

replace_once(src / "main/CMakeLists.txt", '    set(BOARD_DIR "spotpear/sp-esp32-s3-1.28-box")\n',
             '    set(BOARD_DIR "spotpear/sp-esp32-s3-1.28-box")\n'
             '    set(XIAOZHI_WAKE_DEFAULTS_FILE "${CMAKE_CURRENT_SOURCE_DIR}/boards/${BOARD_DIR}/wake_defaults.json")\n')

# Wake settings saved earlier on the robot would replace the phrase packed here.
replace_once(src / "main/audio/wake_words/xiaozhi_wake.cc", "    ApplyNvsWakeOverrides(out);\n", "    (void)&ApplyNvsWakeOverrides;\n")

path = board / "config.json"
config = json.loads(path.read_text(encoding="utf-8"))
config["builds"][0]["sdkconfig_append"] += [
    "CONFIG_LV_USE_BIDI=y",
    "CONFIG_FLASH_CUSTOM_ASSETS=y",
    'CONFIG_CUSTOM_ASSETS_FILE="robi_assets.bin"',
]
path.write_text(json.dumps(config, indent=4) + "\n", encoding="utf-8")
print("patched")
