Licences of the files shipped beside the game that come from other companies (taken word for word from their
official GitHub repositories on 2026-11-12 and 2026-11-15):

AMD-FSR-LICENSE.md          amd_fidelityfx_loader_dx12.dll, amd_fidelityfx_upscaler_dx12.dll,
                            amd_fidelityfx_framegeneration_dx12.dll (AMD FSR, from the FidelityFX / FSR SDK)
NVIDIA-DLSS-LICENSE.txt     nvngx_dlss.dll, nvngx_dlssg.dll (NVIDIA DLSS). These files are distributed under
                            NVIDIA's terms in that file; nothing in this project's MIT licence applies to them.
NVIDIA-Streamline-LICENSE.txt  sl.interposer.dll, sl.common.dll, sl.dlss.dll, sl.dlss_g.dll, sl.pcl.dll, sl.reflex.dll
NVIDIA-Streamline-3rd-party-licenses.md
                            the third-party software inside those Streamline DLLs, as NVIDIA lists it in the
                            Streamline 2.14.16 release.

vcomp140.dll (Microsoft's OpenMP runtime, Visual C++ Redistributable) is not shipped: the launcher downloads it
with Real-ESRGAN when the AI upscaler is turned on. d3dcompiler_47.dll is Microsoft's shader compiler from the
Windows SDK, shipped under the SDK's redistribution terms (D3DCompiler-NOTICE.txt). ncnn.dll, miniupnpc and Real-ESRGAN: see THIRD_PARTY.txt.

OFL-RacingSansOne.txt, OFL-ArchivoBlack.txt, OFL-Arimo.txt, OFL-SairaCondensed.txt
                            fonts\RacingSansOne-Regular.ttf, ArchivoBlack-Regular.ttf, Arimo-Regular.ttf,
                            SairaCondensed-SemiBold.ttf: the in-game menu's fonts, from Google Fonts, under the SIL
                            Open Font License 1.1.

OFL-LiberationSans.txt      the font built into the in-game menu and the notes over the game
                            (sdk\runtime\app\overlay_font.h), under the SIL Open Font License 1.1.

glslang-LICENSE.txt         glslang, the renderer's Vulkan shader compiler, built into the game exes.
Vulkan-Headers-LICENSE.md   Khronos' Vulkan headers, the renderer's Vulkan interface.
Intel-XeSS-LICENSE.txt      Intel's XeSS SDK headers, compiled into the game exes (no XeSS DLL is shipped).
Intel-XeSS-third-party-programs.txt
                            the third-party notices that come with the XeSS SDK.
SMAA-LICENSE.txt            SMAA, the SMAA option's method and lookup tables, built into the game exes.
Kenney-Input-Prompts-LICENSE.txt
                            glyphs\: the PlayStation, Nintendo and Xbox button pictures (Kenney, CC0).
