# Temporary CFF fix for stb_truetype

This copy comes from [stb 9600522](https://github.com/nothings/stb/blob/9600522de53973336fa033a289858a4354cbb04c/stb_truetype.h),
the revision pinned by Soluna's `3rd/stb` submodule.

The upstream SDF generator skips cubic curves in CFF outlines
([nothings/stb#659](https://github.com/nothings/stb/issues/659)).
This patch follows [Jannes1000Orks' suggestion](https://github.com/nothings/stb/issues/659#issuecomment-1923468453)
to turn cubic curves into line segments. It uses the rasterizer's
`stbtt_FlattenCurves` with a tolerance of 0.35 pixels. The first pass counts
the points so the second pass can allocate just the space it needs,
avoiding the example's 4096-point buffer per curve.

Each contour starts with a move vertex so both winding and distance use
the same outline. TrueType glyphs and CFF glyphs without cubic curves
keep their original vertices.

Review the local changes from the Soluna root with
`git diff --no-index 3rd/stb/stb_truetype.h 3rd/stb_truetype/stb_truetype.h`.

Once the submodule includes an upstream fix, switch the includes in
`src/font_manager.c`, `src/font_manager.h` and `src/truetype.h` back to
`<stb/stb_truetype.h>` and remove this directory. Check that `剪贴板 小 C O 8`
renders correctly in Noto Sans CJK SC and still looks the same in
WenQuanYi Zen Hei.
