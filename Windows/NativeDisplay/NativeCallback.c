/* Silly Screens: native SW_DEVICE_CREATE_CALLBACK with no CRT or imports.
 * Windows x64 ABI: HRESULT and LONG are 32 bits, WCHAR is 16 bits.
 * Context is retained by the caller until SwDeviceClose has returned. */
#if !defined(_WIN64)
#error This callback is for Windows x64 only.
#endif
#if !defined(__clang__)
long _InterlockedExchange(long volatile *, long);
#pragma intrinsic(_InterlockedExchange)
#endif
struct callback_context { volatile long result; unsigned short instance[512]; };
_Static_assert(sizeof(long)==4 && sizeof(unsigned short)==2 && sizeof(struct callback_context)==1028,"callback ABI");
__declspec(dllexport) void __stdcall SillyScreensCreated(void *device,long result,void *context,const unsigned short *instance) {
    (void)device;
    if (!context) return;
    struct callback_context *c=(struct callback_context *)context;
    unsigned i=0;
    if(instance) for(;i<511 && instance[i];++i)c->instance[i]=instance[i];
    c->instance[i]=0;
#if defined(__clang__)
    __atomic_store_n(&c->result,result,__ATOMIC_RELEASE);
#else
    _InterlockedExchange(&c->result,result);
#endif
}
