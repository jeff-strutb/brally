#!/bin/sh
# Compile the pause overlay's shaders to SPIR-V into ../ov_vk_spv.h, which is
# checked in: building the app needs no shader compiler.  Run after editing a
# shader here (glslangValidator, from glslang or the Vulkan SDK).
set -e
cd "$(dirname "$0")"
S="ov_quad.vert ov_shrink.frag ov_blur.frag ov_grow.frag ov_panel.frag"
for s in $S; do
  n=k_$(echo $s | tr . _)
  glslangValidator -V --target-env vulkan1.0 --vn $n -o $s.h $s >/dev/null
done
{
  echo "/* ov_vk_spv.h: SPIR-V of the shaders in ov_shaders, written by ov_shaders/build.sh: do not edit. */"
  for s in $S; do
    sed -n '/^const uint32_t/,$p' $s.h | sed 's/^const/static const/'
  done
} > ../ov_vk_spv.h
rm -f *.h
