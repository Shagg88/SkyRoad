# Our changes to the SDK copied from Athelas (see sdk\ORIGIN.txt)

Applied in order. Each patch is the full diff, so the SDK can be refreshed from Athelas and the patches put back.

- 0001 dependencies updated to their latest releases (job 006, 2026-11-01); versions in work\006\deps-report.txt at the time
- 0002 draft XDK 5659 signatures and layout (layout copied from 5849, still to be proven)

- 0003 runtime adapted to Dear ImGui 1.93 (DX12 descriptor allocator, Vulkan PipelineInfoMain) and FidelityFX 2.4 include paths (job 007)

## The rest of the list (added 2026-11-12)

Applied in number order, each in sdk\ with `git apply --directory=sdk <patch>` from the project folder unless said below.

- 0004 diagnostics: XBE_DIAG logging of start-up and file access
- 0005 an empty directory mask finds every file
- 0006 DirectSound notification positions fire
- 0007 a texture rewritten within a frame is uploaded again (D3D12)
- 0008 texture lock diagnostics
- 0009 reads wait for a texture lock
- 0010 more diagnostics
- 0011 every texture lock marks the texture
- 0012 0007 for Vulkan
- 0013 **no patch file**: made by tools\patch_0013_quiet_locks.py (quiets the lock log); run it after 0012
- 0014 Vulkan gamma and brightness
- 0015 text rewritten on every draw is uploaded each time
- 0016 no repeated upload after a rewrite
- 0017 relaunch into a match without system link cleanup
- 0018 texture packs for linear textures
- 0019 linear texture pack hashes stay stable
- 0020 system link through a VPN adapter and [network] join_ip / interface_ip
- 0021 XBE_NET_LOG datagram log
- 0022 a guest thread that fails to start is reported
- 0023 GameInfo.file_data hook: the game may change bytes it reads
- 0024 GameInfo.file_hidden hook: the game may hide files, for skip_intro
- 0025 Vulkan screenshots, stick log (job 163). **Made with absolute paths** (git diff --no-index on C:\...): apply
  with `git apply -p0` after replacing each "a/C:\\CrimsonSkies-Recomp\\work\\163\\orig\\<file>" with the file's
  path in sdk, or redo it as a normal diff. Files: runtime\gpu\vk.cpp, runtime\core\input.cpp.
- 0026 live AI upscale: gpu::pack::g_live, LiveSubmit/LiveTake/LiveWarm, g_live_infer (jobs 171-182). **Absolute
  paths** like 0025 (work\171\orig\...); files: runtime\gpu\texture_pack.h, texture_pack.cpp and the others named
  in its diff headers.
- 0027 XBE_NET_DELAY / XBE_NET_LOSS test tool (job 183). Relative paths.
- 0028 system link hole punching, XBE_NET_PUNCH=0 off (job 195). Relative paths.

Tools patch_0003 ... patch_0024 in tools\ made most of these; the .patch files are the record.
