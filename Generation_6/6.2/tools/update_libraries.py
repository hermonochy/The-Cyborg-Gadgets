#!/usr/bin/env python3
"""Copies the parts of third-party libraries that CyborgOS uses into src/vendor.

    python3 tools/update_libraries.py CHECKOUTS [library ...]

CHECKOUTS is a folder with one git checkout per library, named as in LIBRARIES below. Only the listed sources and the
headers they include are taken. Arduino gives a sketch no include folders, so every include is rewritten to a path
relative to its file, and each source starts by including the library's config.h, which is kept in src/vendor.
"""

import pathlib
import re
import shutil
import sys

VENDOR = pathlib.Path(__file__).resolve().parent.parent / "src" / "vendor"

LIBRARIES = {
    "libwebp": {
        "version": "v1.6.0",
        "sources": ["src/dec/*.c", "src/demux/demux.c", "src/demux/anim_decode.c", "src/dsp/alpha_processing.c", "src/dsp/cpu.c", "src/dsp/dec.c",
                    "src/dsp/dec_clip_tables.c", "src/dsp/filters.c", "src/dsp/lossless.c", "src/dsp/rescaler.c", "src/dsp/upsampling.c",
                    "src/dsp/yuv.c", "src/utils/bit_reader_utils.c", "src/utils/color_cache_utils.c", "src/utils/filters_utils.c",
                    "src/utils/huffman_utils.c", "src/utils/palette.c", "src/utils/quant_levels_dec_utils.c", "src/utils/random_utils.c",
                    "src/utils/rescaler_utils.c", "src/utils/thread_utils.c", "src/utils/utils.c"],
        "folders": [""],
        "licence": "COPYING",
    },
    "opus": {
        "version": "v1.5.2",
        "sources": ["src/opus.c", "src/opus_decoder.c", "src/extensions.c"]
                   + [f"celt/{name}.c" for name in "bands celt celt_decoder cwrs entcode entdec entenc kiss_fft laplace mathops mdct modes pitch celt_lpc quant_bands rate vq".split()]
                   + [f"silk/{name}.c" for name in ("CNG code_signs init_decoder decode_core decode_frame decode_parameters decode_indices decode_pulses decoder_set_fs "
                      "dec_API gain_quant interpolate NLSF_decode PLC shell_coder tables_gain tables_LTP tables_NLSF_CB_NB_MB tables_NLSF_CB_WB tables_other "
                      "tables_pitch_lag tables_pulses_per_block NLSF_unpack stereo_MS_to_LR stereo_decode_pred bwexpander_32 bwexpander decode_pitch "
                      "inner_prod_aligned lin2log log2lin LPC_analysis_filter LPC_inv_pred_gain table_LSF_cos NLSF2A NLSF_stabilize NLSF_VQ_weights_laroia "
                      "pitch_est_tables resampler resampler_down2_3 resampler_down2 resampler_private_AR2 resampler_private_down_FIR resampler_private_IIR_FIR "
                      "resampler_private_up2_HQ resampler_rom sort sum_sqr_shift LPC_fit").split()],
        "folders": ["include", "celt", "silk", "silk/fixed", "src", ""],
        "licence": "COPYING",
    },
    "h264bsd": {
        "version": "42bcb5d753ad",
        "sources": ["src/*.c"],
        "folders": ["src"],
        "licence": "LICENSE.md",
    },
    "arduino-libhelix": {
        "target": "helix-aac",
        "version": "1c98fa0739f8",
        "sources": ["src/libhelix-aac/*.c"],
        "folders": ["src/libhelix-aac", "src"],
        "strip": "src/libhelix-aac/",
        "skip": ["utils/helix_memory.h"],  # config.h has its own.
        "licence": None,  # Each file carries the RealNetworks licence.
    },
}

SINGLE_FILES = ["pl_mpeg/pl_mpeg.h", "stb/stb_vorbis.c", "dr_libs/dr_flac.h"]

INCLUDE = re.compile(r'^([ \t]*#[ \t]*include[ \t]+)[<"]([\w./+-]+)[>"]', re.M)


def update(name: str, checkouts: pathlib.Path) -> None:
    library = LIBRARIES[name]
    root = checkouts / name
    target = VENDOR / library.get("target", name)
    config = target / "config.h"
    settings = config.read_text()
    shutil.rmtree(target)
    target.mkdir()
    config.write_text(settings)

    sources = [path for pattern in library["sources"] for path in sorted(root.glob(pattern))]
    pending = list(sources)
    taken = {}

    def destination(path: pathlib.Path) -> pathlib.Path:
        relative = str(path.relative_to(root))
        strip = library.get("strip", "")
        relative = relative[len(strip):] if strip and relative.startswith(strip) else relative
        if path.suffix == ".c" and path not in sources:
            relative = relative[:-2] + ".inc.h"  # Included by another file, so it must not be compiled alone. Arduino copies no .inc files.
        return target / relative

    while pending:
        path = pending.pop()
        if path in taken:
            continue
        output = destination(path)
        taken[path] = output
        text = path.read_text(encoding="utf-8", errors="replace")

        def replace(match: re.Match) -> str:
            if match.group(2) in library.get("skip", []):
                return "//" + match.group(0)
            for folder in [path.parent] + [root / folder for folder in library["folders"]]:
                candidate = (folder / match.group(2)).resolve()
                if candidate.is_file() and root.resolve() in candidate.parents:
                    pending.append(candidate)
                    here, there = output.parent, destination(candidate)
                    steps = pathlib.Path(*[".."] * len(here.relative_to(target).parts)) / there.relative_to(target)
                    return f'{match.group(1)}"{steps}"'
            return match.group(0)

        text = INCLUDE.sub(replace, text)
        if path in sources:
            depth = "../" * len(output.parent.relative_to(target).parts)
            text = f'#include "{depth}config.h"\n' + text
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(text)
    if library["licence"]:
        shutil.copy(root / library["licence"], target / "LICENSE")
    print(f"{name}: {len(sources)} sources, {len(taken) - len(sources)} headers")


def update_single_files(checkouts: pathlib.Path) -> None:
    """Libraries that are one file. The sources beside them in src/vendor/single choose their options."""
    for file in SINGLE_FILES:
        target = VENDOR / "single" / (pathlib.Path(file).stem + ".inc.h" if file.endswith(".c") else pathlib.Path(file).name)
        shutil.copy(checkouts / file, target)
    # The decompressor out of miniz, under names of its own because the chip's ROM has another copy.
    parts = [(checkouts / "miniz" / name).read_text() for name in ("miniz_common.h", "miniz_tinfl.h", "miniz_tinfl.c")]
    text = re.sub(r'#include "miniz\w*\.h"\n', "", "".join(parts))
    (VENDOR / "single" / "tinfl.inc.h").write_text(text)
    print(f"single files: {len(SINGLE_FILES) + 1}")


def main() -> None:
    checkouts = pathlib.Path(sys.argv[1]).resolve()
    for name in sys.argv[2:] or [*LIBRARIES, "single"]:
        update_single_files(checkouts) if name == "single" else update(name, checkouts)


if __name__ == "__main__":
    main()
