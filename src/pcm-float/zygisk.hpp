// Minimal declaration of Magisk's Zygisk module ABI, API version 4 (Magisk 26.0 and later), written for this
// module. Only the parts it uses are declared; the layout of api_table and module_abi must match Magisk's.
#pragma once

#include <jni.h>
#include <sys/types.h>

#define ZYGISK_API_VERSION 4

namespace zygisk {

struct Api;
struct AppSpecializeArgs;
struct ServerSpecializeArgs;

class ModuleBase {
public:
    virtual void onLoad(Api *, JNIEnv *) {}
    virtual void preAppSpecialize(AppSpecializeArgs *) {}
    virtual void postAppSpecialize(const AppSpecializeArgs *) {}
    virtual void preServerSpecialize(ServerSpecializeArgs *) {}
    virtual void postServerSpecialize(const ServerSpecializeArgs *) {}
};

struct AppSpecializeArgs {
    // Required arguments, present on every Android version. Optional ones follow in Magisk's header.
    jint &uid;
    jint &gid;
    jintArray &gids;
    jint &runtime_flags;
    jobjectArray &rlimits;
    jint &mount_external;
    jstring &se_info;
    jstring &nice_name;
    jstring &instruction_set;
    jstring &app_data_dir;
    AppSpecializeArgs() = delete;
};

enum Option : int {
    FORCE_DENYLIST_UNMOUNT = 0,
    DLCLOSE_MODULE_LIBRARY = 1,
};

namespace internal {

struct module_abi {
    long api_version;
    ModuleBase *impl;
    void (*preAppSpecialize)(ModuleBase *, AppSpecializeArgs *);
    void (*postAppSpecialize)(ModuleBase *, const AppSpecializeArgs *);
    void (*preServerSpecialize)(ModuleBase *, ServerSpecializeArgs *);
    void (*postServerSpecialize)(ModuleBase *, const ServerSpecializeArgs *);

    explicit module_abi(ModuleBase *module) : api_version(ZYGISK_API_VERSION), impl(module) {
        preAppSpecialize = [](ModuleBase *m, AppSpecializeArgs *a) { m->preAppSpecialize(a); };
        postAppSpecialize = [](ModuleBase *m, const AppSpecializeArgs *a) { m->postAppSpecialize(a); };
        preServerSpecialize = [](ModuleBase *m, ServerSpecializeArgs *a) { m->preServerSpecialize(a); };
        postServerSpecialize = [](ModuleBase *m, const ServerSpecializeArgs *a) { m->postServerSpecialize(a); };
    }
};

struct api_table {
    void *impl;
    bool (*registerModule)(api_table *, module_abi *);
    void (*hookJniNativeMethods)(JNIEnv *, const char *, JNINativeMethod *, int);
    void (*pltHookRegister)(dev_t, ino_t, const char *, void *, void **);
    bool (*exemptFd)(int);
    bool (*pltHookCommit)();
    int (*connectCompanion)(void *);
    void (*setOption)(void *, Option);
    int (*getModuleDir)(void *);
    uint32_t (*getFlags)(void *);
};

}  // namespace internal

struct Api {
    // A socket to the module's companion handler (REGISTER_ZYGISK_COMPANION), which runs as root in a process of its
    // own; valid in pre*Specialize; -1 if unavailable.
    int connectCompanion() { return tbl->connectCompanion ? tbl->connectCompanion(tbl->impl) : -1; }
    // A directory fd of this module's folder, valid in pre*Specialize; -1 if unavailable.
    int getModuleDir() { return tbl->getModuleDir ? tbl->getModuleDir(tbl->impl) : -1; }
    void pltHookRegister(dev_t dev, ino_t inode, const char *symbol, void *newFunc, void **oldFunc) {
        if (tbl->pltHookRegister) tbl->pltHookRegister(dev, inode, symbol, newFunc, oldFunc);
    }
    bool pltHookCommit() { return tbl->pltHookCommit != nullptr && tbl->pltHookCommit(); }
    void setOption(Option opt) {
        if (tbl->setOption) tbl->setOption(tbl->impl, opt);
    }
    internal::api_table *tbl;
};

namespace internal {
template <class T>
void entry_impl(api_table *table, JNIEnv *env) {
    static Api api;
    api.tbl = table;
    static T module;
    ModuleBase *m = &module;
    static module_abi abi(m);
    if (!table->registerModule(table, &abi)) return;
    m->onLoad(&api, env);
}
}  // namespace internal

}  // namespace zygisk

#define REGISTER_ZYGISK_MODULE(clazz)                                                          \
    extern "C" [[gnu::visibility("default")]] void zygisk_module_entry(                        \
        zygisk::internal::api_table *table, JNIEnv *env) {                                     \
        zygisk::internal::entry_impl<clazz>(table, env);                                       \
    }

#define REGISTER_ZYGISK_COMPANION(func)                                                        \
    extern "C" [[gnu::visibility("default")]] void zygisk_companion_entry(int client) { func(client); }
