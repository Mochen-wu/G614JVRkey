// kmod_info stub, as Xcode generates for a kext target: the module start / stop are Lilu's plugin entry points.
#include <mach/mach_types.h>
extern kern_return_t _start(kmod_info_t *ki, void *data);
extern kern_return_t _stop(kmod_info_t *ki, void *data);
extern kern_return_t G614JVRkey_kern_start(kmod_info_t *ki, void *data);
extern kern_return_t G614JVRkey_kern_stop(kmod_info_t *ki, void *data);
__attribute__((visibility("default"))) KMOD_EXPLICIT_DECL(org.g614jvr.G614JVRkey, "1.0.0", _start, _stop)
__private_extern__ kmod_start_func_t *_realmain = G614JVRkey_kern_start;
__private_extern__ kmod_stop_func_t *_antimain = G614JVRkey_kern_stop;
__private_extern__ int _kext_apple_cc = __APPLE_CC__;
