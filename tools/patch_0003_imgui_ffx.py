"""SDK patch 0003: adapt the runtime to Dear ImGui 1.92+ (1.93) and to FidelityFX 2.4's header layout.
Exact text edits; stops without writing anything if a pattern is not found. Usage: python patch_0003_imgui_ffx.py <sdk>"""
import os, re, sys

sdk = sys.argv[1]
edits = {
    'runtime/gpu/d3d12.cpp': [
        ('bool D3D12Backend::Init(uint32_t width, uint32_t height) {',
         '// the menu (ImGui 1.92+) gets its texture descriptors from ui_heap_ through an allocator\n'
         'constexpr int kUiDescriptors = 64;\n\n'
         'bool D3D12Backend::Init(uint32_t width, uint32_t height) {'),
        ('    ImGui_ImplDX12_Init(dev_.Get(), kFrames, bb_fmt_, ui_heap_.Get(),\n'
         '                        ui_heap_->GetCPUDescriptorHandleForHeapStart(), ui_heap_->GetGPUDescriptorHandleForHeapStart());',
         '    static D3D12_CPU_DESCRIPTOR_HANDLE s_cpu0;\n'
         '    static D3D12_GPU_DESCRIPTOR_HANDLE s_gpu0;\n'
         '    static UINT s_inc;\n'
         '    static std::vector<int> s_free;\n'
         '    s_cpu0 = ui_heap_->GetCPUDescriptorHandleForHeapStart();\n'
         '    s_gpu0 = ui_heap_->GetGPUDescriptorHandleForHeapStart();\n'
         '    s_inc = dev_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);\n'
         '    s_free.clear();\n'
         '    for (int i = kUiDescriptors - 1; i >= 0; --i) s_free.push_back(i);\n'
         '    ImGui_ImplDX12_InitInfo ui;\n'
         '    ui.Device = dev_.Get();\n'
         '    ui.CommandQueue = queue_.Get();\n'
         '    ui.NumFramesInFlight = kFrames;\n'
         '    ui.RTVFormat = bb_fmt_;\n'
         '    ui.DSVFormat = DXGI_FORMAT_UNKNOWN;\n'
         '    ui.SrvDescriptorHeap = ui_heap_.Get();\n'
         '    ui.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* c, D3D12_GPU_DESCRIPTOR_HANDLE* g) {\n'
         '        if (s_free.empty()) { c->ptr = 0; g->ptr = 0; return; }\n'
         '        int i = s_free.back();\n'
         '        s_free.pop_back();\n'
         '        c->ptr = s_cpu0.ptr + SIZE_T(i) * s_inc;\n'
         '        g->ptr = s_gpu0.ptr + UINT64(i) * s_inc;\n'
         '    };\n'
         '    ui.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE c, D3D12_GPU_DESCRIPTOR_HANDLE) {\n'
         '        s_free.push_back(int((c.ptr - s_cpu0.ptr) / s_inc));\n'
         '    };\n'
         '    ImGui_ImplDX12_Init(&ui);'),
        ('CreateHeap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, true, ui_heap_);',
         'CreateHeap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kUiDescriptors, true, ui_heap_);'),
    ],
    'runtime/gpu/vk.cpp': [
        ('ImGui_ImplVulkan_LoadFunctions([](const char* name, void* inst)',
         'ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_2, [](const char* name, void* inst)'),
        ('    ii.DescriptorPool = ui_pool_;\n',
         '    ii.ApiVersion = VK_API_VERSION_1_2;\n'
         '    ii.DescriptorPoolSize = 32;  // ImGui 1.92+ makes its own pool (sampled images + samplers)\n'),
        ('ii.MSAASamples', 'ii.PipelineInfoMain.MSAASamples'),
        ('ii.PipelineRenderingCreateInfo', 'ii.PipelineInfoMain.PipelineRenderingCreateInfo'),
    ],
}

new = {}
for rel, pairs in edits.items():
    p = os.path.join(sdk, rel)
    t = open(p, encoding='utf-8').read()
    for old, rep in pairs:
        if old not in t:
            sys.exit(f'{rel}: pattern not found: {old[:60]!r}')
        t = t.replace(old, rep)
    new[p] = t

# FidelityFX 2.4 headers include each other by paths of its own source tree: point them at our flat copy
ffx = os.path.join(sdk, 'third_party', 'ffx')
names = {}
for root, _, files in os.walk(ffx):
    for f in files:
        names[f.lower()] = os.path.join(root, f)
for root, _, files in os.walk(ffx):
    for f in files:
        if not f.endswith('.h'):
            continue
        p = os.path.join(root, f)
        t = new.get(p) or open(p, encoding='utf-8', errors='replace').read()

        def fix(m):
            target = names.get(os.path.basename(m.group(1)).lower())
            if not target:
                return m.group(0)
            return '#include "' + os.path.relpath(target, root).replace('\\', '/') + '"'
        t2 = re.sub(r'#include\s+"([^"]*/[^"]+\.h)"', fix, t)
        if t2 != t:
            new[p] = t2
            print(f'ffx include paths fixed: {os.path.relpath(p, sdk)}')

for p, t in new.items():
    open(p, 'w', encoding='utf-8', newline='\n').write(t)
print(f'patch 0003 applied to {len(new)} files')
