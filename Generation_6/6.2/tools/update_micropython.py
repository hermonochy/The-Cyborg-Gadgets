#!/usr/bin/env python3
"""Refreshes src/vendor/micropython from a MicroPython checkout.

Needed after changing port/mpconfigport.h, after using a new MP_QSTR_ name in port/, or to move to another MicroPython
release. New watch commands do not need it.

    git clone --depth 1 --branch v1.29.0 https://github.com/micropython/micropython /tmp/micropython
    python3 tools/update_micropython.py /tmp/micropython

Requires make and a C compiler. The generated files are part of CyborgOS, so an ordinary build needs none of this.
"""

import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

TARGET = pathlib.Path(__file__).resolve().parent.parent / "src" / "vendor" / "micropython"

EXTMOD = ["modbinascii.c", "modhashlib.c", "modheapq.c", "modjson.c", "modrandom.c", "modre.c", "modtime.c"]
SHARED = ["shared/timeutils/timeutils.c", "shared/runtime/gchelper_generic.c"]
HEADERS = ["extmod/misc.h", "extmod/modtime.h", "extmod/modplatform.h", "shared/timeutils/timeutils.h", "shared/runtime/gchelper.h",
           "shared/runtime/interrupt_char.h"]
INCLUDED = ["lib/re1.5/re1.5.h", "lib/re1.5/compilecode.c", "lib/re1.5/recursiveloop.c", "lib/re1.5/charclass.c",
            "lib/crypto-algorithms/sha256.h", "lib/crypto-algorithms/sha256.c", "lib/uzlib/uzlib.h", "lib/uzlib/defl_static.h",
            "lib/uzlib/uzlib_conf.h"]
# Machine code, saved bytecode and threads stay out.
UNUSED = re.compile(r"^(asm|emitinline|emitn|nlr(aarch64|mips|powerpc|rv32|rv64|thumb|x64|x86|xtensa)|persistentcode|frozenmod|modthread|mkrules|ringbuf|smallint_unused)")

MAKEFILE = """
MICROPYTHON_TOP = {source}
BUILD = build
include $(MICROPYTHON_TOP)/py/mkenv.mk
include $(TOP)/py/py.mk
MICROPY_ROM_TEXT_COMPRESSION = 0
CFLAGS += -I{port_parent} -I$(TOP) -I$(BUILD) -std=gnu11
SRC_QSTR += {scanned}
all: $(addprefix $(BUILD)/genhdr/,moduledefs.h mpversion.h qstrdefs.generated.h root_pointers.h)
include $(TOP)/py/mkrules.mk
"""


def relative_includes(path: pathlib.Path) -> None:
    """Arduino gives sketches no include folders of their own, so every include has to lead from file to file."""
    text = path.read_text()

    def replace(match: re.Match) -> str:
        wanted = match.group(2)
        if wanted.startswith("lib/") and wanted.endswith(".c"):
            wanted = wanted[:-2] + ".inc.h"
        if not (TARGET / wanted).exists():
            return match.group(0)
        steps = "../" * len(path.relative_to(TARGET).parts[:-1])
        return f'{match.group(1)}"{steps}{wanted}"'

    path.write_text(re.sub(r'^(\s*#\s*include\s+)[<"]([\w./-]+)[>"]', replace, text, flags=re.M))


def main() -> None:
    source = pathlib.Path(sys.argv[1]).resolve()
    for folder in ("py", "extmod", "shared", "lib", "genhdr"):
        shutil.rmtree(TARGET / folder, ignore_errors=True)
    for path in sorted((source / "py").glob("*.[ch]")):
        if UNUSED.match(path.name) and path.suffix == ".c":
            continue
        (TARGET / "py").mkdir(exist_ok=True)
        shutil.copy(path, TARGET / "py" / path.name)
    for name in ["extmod/" + name for name in EXTMOD] + SHARED + HEADERS + INCLUDED:
        if not (source / name).exists():
            continue
        # Files that others include must not be compiled on their own.
        target = TARGET / (name[:-2] + ".inc.h" if name in INCLUDED and name.endswith(".c") else name)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(source / name, target)
    shutil.copy(source / "LICENSE", TARGET / "LICENSE")

    with tempfile.TemporaryDirectory() as work:
        # The scan has to see plain include paths, so the bridge is copied and restored to them.
        port = pathlib.Path(work) / "port"
        shutil.copytree(TARGET / "port", port)
        for path in port.iterdir():
            path.write_text(re.sub(r'"(?:\.\./)+((?:py|port|extmod|shared|lib)/)', r'"\1', path.read_text()))
        shutil.copy(port / "mpconfigport.h", pathlib.Path(work) / "mpconfigport.h")
        scanned = [str(port / "ScriptBridge.c")] + ["extmod/" + name for name in EXTMOD] + SHARED
        (pathlib.Path(work) / "Makefile").write_text(MAKEFILE.format(source=source, port_parent=work, scanned=" ".join(scanned)))
        subprocess.run(["make", "-s", "-C", work, "all"], check=True)
        (TARGET / "genhdr").mkdir()
        for name in ("moduledefs.h", "mpversion.h", "qstrdefs.generated.h", "root_pointers.h"):
            shutil.copy(pathlib.Path(work) / "build" / "genhdr" / name, TARGET / "genhdr" / name)

    config = TARGET / "py" / "mpconfig.h"
    config.write_text(config.read_text().replace("#include <mpconfigport.h>", '#include "../port/mpconfigport.h"'))
    for path in TARGET.rglob("*"):
        if path.suffix in (".c", ".h"):
            relative_includes(path)
    for path in TARGET.rglob("*.h"):  # Macros that name files, such as MICROPY_MPHALPORT_H.
        path.write_text(re.sub(r'^(#define MICROPY_(?:MPHALPORT_H|PY_TIME_INCLUDEFILE)\s+)"(?:\.\./)*port/', r'\1"../port/', path.read_text(), flags=re.M))
    count = len(list(TARGET.rglob("*.c")))
    print(f"{count} source files in {TARGET}")


if __name__ == "__main__":
    main()
