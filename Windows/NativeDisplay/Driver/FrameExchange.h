#pragma once
// Direct desktop surface readback for the experimental Silly Screens IddCx driver.
// The interface is administrator/SYSTEM-only in the driver INF; no network listener.
#include <winioctl.h>
#include <cstdint>
#include <cstring>
#ifdef SILLY_BOTTOM_DISPLAY
// Separate package, UMDF host group, capture interface and monitor identity.
static const GUID SILLY_FRAME_INTERFACE={0x484b3f57,0x56e4,0x4c36,{0xa5,0x8e,0x37,0x97,0xd7,0x4d,0x6b,0xd5}};
static const GUID SILLY_MONITOR_CONTAINER={0xc7820da6,0xd806,0x4214,{0xb5,0xc4,0x18,0x72,0xe3,0x8f,0xc2,0xa1}};
#else
static const GUID SILLY_FRAME_INTERFACE={0x484b3f56,0x56e4,0x4c36,{0xa5,0x8e,0x37,0x97,0xd7,0x4d,0x6b,0xd5}};
static const GUID SILLY_MONITOR_CONTAINER={0xc7820da5,0xd806,0x4214,{0xb5,0xc4,0x18,0x72,0xe3,0x8f,0xc2,0xa1}};
#endif
static constexpr ULONG SILLY_READ_FRAME=CTL_CODE(FILE_DEVICE_UNKNOWN,0x800,METHOD_BUFFERED,FILE_READ_ACCESS);
struct SillyFrameHeader { uint32_t magic,version,width,height,stride,sequence; };
static_assert(sizeof(SillyFrameHeader)==24,"Frame wire layout");
static constexpr size_t SILLY_MAX_BYTES=1280u*768u*4u;
static SRWLOCK sillyFrameLock=SRWLOCK_INIT;
static SillyFrameHeader sillyHeader={};
static uint8_t sillyPixels[SILLY_MAX_BYTES];
static uint32_t sillySequence=0;
static void SillyInvalidateFrame(){
    AcquireSRWLockExclusive(&sillyFrameLock);
    sillyHeader={};
    ReleaseSRWLockExclusive(&sillyFrameLock);
}
EVT_IDD_CX_DEVICE_IO_CONTROL SillyScreensReadFrame;
_Use_decl_annotations_
VOID SillyScreensReadFrame(WDFDEVICE Device,WDFREQUEST Request,size_t OutputBufferLength,size_t InputBufferLength,ULONG IoControlCode){
    UNREFERENCED_PARAMETER(Device);
    if(IoControlCode!=SILLY_READ_FRAME||InputBufferLength!=0){
        WdfRequestComplete(Request,STATUS_INVALID_DEVICE_REQUEST);return;
    }
    AcquireSRWLockShared(&sillyFrameLock);
    if(!sillyHeader.magic){ReleaseSRWLockShared(&sillyFrameLock);WdfRequestComplete(Request,STATUS_DEVICE_NOT_READY);return;}
    size_t pixelBytes=size_t(sillyHeader.stride)*sillyHeader.height;
    size_t total=sizeof(sillyHeader)+pixelBytes;
    if(OutputBufferLength<total){ReleaseSRWLockShared(&sillyFrameLock);WdfRequestComplete(Request,STATUS_BUFFER_TOO_SMALL);return;}
    void* buffer=nullptr;
    NTSTATUS status=WdfRequestRetrieveOutputBuffer(Request,total,&buffer,nullptr);
    if(NT_SUCCESS(status)){
        memcpy(buffer,&sillyHeader,sizeof(sillyHeader));
        memcpy(static_cast<uint8_t*>(buffer)+sizeof(sillyHeader),sillyPixels,pixelBytes);
    }
    ReleaseSRWLockShared(&sillyFrameLock);
    WdfRequestCompleteWithInformation(Request,status,NT_SUCCESS(status)?total:0);
}
class SillyFramePublisher {
    ID3D11Device* device;
    ID3D11DeviceContext* context;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
    D3D11_TEXTURE2D_DESC stageDesc={};
public:
    SillyFramePublisher(ID3D11Device* d,ID3D11DeviceContext* c):device(d),context(c){SillyInvalidateFrame();}
    ~SillyFramePublisher(){SillyInvalidateFrame();}
    void Publish(IDXGIResource* resource){
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        if(!resource||FAILED(resource->QueryInterface(IID_PPV_ARGS(&texture))))return;
        D3D11_TEXTURE2D_DESC desc={};texture->GetDesc(&desc);
        if(!desc.Width||!desc.Height||desc.Width>1280||desc.Height>768||desc.SampleDesc.Count!=1||desc.ArraySize!=1||desc.MipLevels!=1)return;
        bool rgba=desc.Format==DXGI_FORMAT_R8G8B8A8_UNORM||desc.Format==DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        if(!rgba&&desc.Format!=DXGI_FORMAT_B8G8R8A8_UNORM&&desc.Format!=DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)return;
        if(!staging||stageDesc.Width!=desc.Width||stageDesc.Height!=desc.Height||stageDesc.Format!=desc.Format){
            staging.Reset();stageDesc=desc;stageDesc.Usage=D3D11_USAGE_STAGING;stageDesc.BindFlags=0;
            stageDesc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;stageDesc.MiscFlags=0;
            if(FAILED(device->CreateTexture2D(&stageDesc,nullptr,&staging)))return;
        }
        context->CopyResource(staging.Get(),texture.Get());
        D3D11_MAPPED_SUBRESOURCE map={};if(FAILED(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&map)))return;
        const uint32_t rowBytes=desc.Width*4u;
        if(map.pData&&map.RowPitch>=rowBytes){
            AcquireSRWLockExclusive(&sillyFrameLock);
            for(uint32_t y=0;y<desc.Height;y++){
                const auto* from=static_cast<const uint8_t*>(map.pData)+size_t(y)*map.RowPitch;
                auto* to=sillyPixels+size_t(y)*rowBytes;
                memcpy(to,from,rowBytes);
                if(rgba)for(uint32_t x=0;x<rowBytes;x+=4){uint8_t v=to[x];to[x]=to[x+2];to[x+2]=v;}
            }
            sillyHeader={0x31465353u,1,desc.Width,desc.Height,rowBytes,++sillySequence};
            ReleaseSRWLockExclusive(&sillyFrameLock);
        }
        context->Unmap(staging.Get(),0);
    }
};
