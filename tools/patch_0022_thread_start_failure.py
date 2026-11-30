"""SDK patch 0022: a host thread that cannot be created is reported, and its guest thread ends instead of hanging.

Review 2026-11-05: Spawn ignored a failed CreateThread / pthread_create, and StartThread had already registered the
guest thread, so it stayed registered and unsignalled: anything waiting on it waited forever, silently. Now Spawn
says whether the thread started (and frees the callback when not); StartThread then logs the failure with the
guest's start address, takes the thread out of the list, drops its start record and signals it as exited
(STATUS_NO_MEMORY), so waits on it finish. StartHostThread logs a failure too.
Usage: python patch_0022_thread_start_failure.py <sdk/runtime> [--check]
"""
import sys, pathlib

EDITS = [
    ('''// recompiled code nests host frames as deep as the guest's calls, give it room
void Spawn(std::function<void()> fn) {
    auto* f = new std::function<void()>(std::move(fn));''',
     '''// recompiled code nests host frames as deep as the guest's calls, give it room. False: no thread (patch 0022)
bool Spawn(std::function<void()> fn) {
    auto* f = new std::function<void()>(std::move(fn));'''),
    ('''    HANDLE h = ::CreateThread(nullptr, 64u << 20, entry, f, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (h) ::CloseHandle(h);
#else''', '''    HANDLE h = ::CreateThread(nullptr, 64u << 20, entry, f, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!h) {
        LOGE("threads: host thread not created (error %lu)", GetLastError());
        delete f;
        return false;
    }
    ::CloseHandle(h);
    return true;
#else'''),
    ('''    pthread_t th;
    pthread_create(&th, &attr, [](void* p) -> void* {
        ApplyAffinity();
        std::unique_ptr<std::function<void()>> g(static_cast<std::function<void()>*>(p));
        (*g)();
        return nullptr;
    }, f);
    pthread_detach(th);
    pthread_attr_destroy(&attr);
#endif
}''', '''    pthread_t th;
    int err = pthread_create(&th, &attr, [](void* p) -> void* {
        ApplyAffinity();
        std::unique_ptr<std::function<void()>> g(static_cast<std::function<void()>*>(p));
        (*g)();
        return nullptr;
    }, f);
    pthread_attr_destroy(&attr);
    if (err) {
        LOGE("threads: host thread not created (error %d)", err);
        delete f;
        return false;
    }
    pthread_detach(th);
    return true;
#endif
}'''),
    ('''void StartThread(ThreadRef t) {
    Register(t);
    Spawn([t] {''', '''void StartThread(ThreadRef t) {
    Register(t);
    bool started = Spawn([t] {'''),
    ('''        LOGI("thread %X returned %08X", t->id, code);
        MarkExited(*t, code);
        Unregister(t.get());
        t_current.reset();
    });
}''', '''        LOGI("thread %X returned %08X", t->id, code);
        MarkExited(*t, code);
        Unregister(t.get());
        t_current.reset();
    });
    if (!started) {
        // patch 0022: no host thread: the guest thread ends now, so nothing waits on it forever
        StartInfo si{};
        {
            std::lock_guard<std::mutex> lock(g_start_lock);
            auto it = g_start.find(t.get());
            if (it != g_start.end()) {
                si = it->second;
                g_start.erase(it);
            }
        }
        LOGE("thread %X (start %08X) could not run: no host thread; it ends at once", t->id,
             si.system_routine ? si.system_routine : si.start_routine);
        MarkExited(*t, 0xC0000017);  // STATUS_NO_MEMORY
        Unregister(t.get());
    }
}'''),
]


def main():
    f = pathlib.Path(sys.argv[1]) / 'kernel/threads.cpp'
    check = '--check' in sys.argv
    raw = f.read_bytes().decode('utf-8')
    crlf = '\r\n' in raw
    text = raw.replace('\r\n', '\n')
    ok = True
    for old, new in EDITS:
        n = text.count(old)
        print(f'threads.cpp: {n} match: {old.strip().splitlines()[0][:70]}')
        ok &= n == 1
        text = text.replace(old, new)
    # StartHostThread's Spawn: say when it fails
    old = '''    Spawn([t, fn, n] {
        t_current = t;
        NameHostThread(n.c_str());
        X86Context ctx;
        InitContext(*t, ctx);
        fn(ctx);
        t_current.reset();
    });
}'''
    n = text.count(old)
    print(f'threads.cpp: {n} match: StartHostThread Spawn')
    ok &= n == 1
    text = text.replace(old, '''    if (!Spawn([t, fn, n] {
            t_current = t;
            NameHostThread(n.c_str());
            X86Context ctx;
            InitContext(*t, ctx);
            fn(ctx);
            t_current.reset();
        }))
        LOGE("threads: %s could not start: no host thread", n.c_str());  // patch 0022
}''')
    if not ok:
        sys.exit(1)
    if not check:
        f.write_bytes((text.replace('\n', '\r\n') if crlf else text).encode('utf-8'))
    print('check only, nothing written' if check else 'written')


if __name__ == '__main__':
    main()
