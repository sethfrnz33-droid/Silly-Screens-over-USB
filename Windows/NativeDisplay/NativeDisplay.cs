using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Threading;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.ServiceProcess;
using System.Text;
using System.Windows.Forms;
using Microsoft.Win32.SafeHandles;

// Owns one software-enumerated IddCx monitor. Closing the handle removes the monitor.
// No external display utility, desktop duplication or GDI screen capture is involved.
public sealed class NativeDisplay : IDisposable {
    const string HardwareId="SillyScreensDisplay";
    static readonly Guid TopInterfaceId=new Guid("484b3f56-56e4-4c36-a58e-3797d74d6bd5"),BottomInterfaceId=new Guid("484b3f57-56e4-4c36-a58e-3797d74d6bd5");
    const string BottomHardwareId="SillyScreensBottomDisplay";
    readonly bool bottomDisplay;
    const uint ReadFrame=0x00226000; // CTL_CODE(FILE_DEVICE_UNKNOWN,0x800,METHOD_BUFFERED,FILE_READ_ACCESS)
    const int Header=24, MaxBytes=1280*768*4;
    readonly object gate=new object();
    readonly byte[] wire=new byte[Header+MaxBytes];
    IntPtr device;
    SafeFileHandle file;
    IntPtr callbackModule,callbackContext,callbackAddress;
    const int CallbackContextBytes=1028;
    bool disposed;readonly bool readerOnly;
    public NativeDisplay():this(false){}
    public NativeDisplay(bool reader):this(reader,false){}
    public NativeDisplay(bool reader,bool bottom){readerOnly=reader;bottomDisplay=bottom;}
    public static bool ServiceRunning(){try{using(var service=new ServiceController("SillyScreensDisplayHost"))return service.Status==ServiceControllerStatus.Running;}catch(InvalidOperationException){return false;}catch(Win32Exception){return false;}}
    public bool CreatedDevice { get { return device!=IntPtr.Zero; } }
    public int CreationResult { get { lock(gate){if(callbackContext==IntPtr.Zero)return int.MinValue;int result=Marshal.ReadInt32(callbackContext);Thread.MemoryBarrier();return result;} } }
    public string EnumerationParent { get; private set; }
    public string InstanceId { get { lock(gate){return CreationResult==int.MinValue?null:Marshal.PtrToStringUni(IntPtr.Add(callbackContext,4));} } }

    [StructLayout(LayoutKind.Sequential)]
    struct CreateInfo { public uint Size; public IntPtr Instance,HardwareIds,CompatibleIds,Container; public uint Capabilities;public IntPtr Description,Location,Security; }
    [UnmanagedFunctionPointer(CallingConvention.Winapi)]
    delegate void Created(IntPtr device,int result,IntPtr context,IntPtr instance);
    [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern int SwDeviceCreate(string enumerator,string parent,ref CreateInfo info,uint count,IntPtr properties,IntPtr callback,IntPtr context,out IntPtr device);
    [DllImport("cfgmgr32.dll",ExactSpelling=true)] static extern void SwDeviceClose(IntPtr device);
    [DllImport("advapi32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern bool ConvertStringSecurityDescriptorToSecurityDescriptor(string s,uint revision,out IntPtr security,IntPtr size);
    [DllImport("kernel32.dll")] static extern IntPtr LocalFree(IntPtr memory);
    [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern uint CM_Get_Device_Interface_List_SizeW(out uint size,ref Guid guid,string deviceId,uint flags);
    [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern uint CM_Get_Device_Interface_ListW(ref Guid guid,string deviceId,[Out] char[] list,uint size,uint flags);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern SafeFileHandle CreateFile(string path,uint access,uint share,IntPtr security,uint disposition,uint flags,IntPtr template);
    [DllImport("kernel32.dll",SetLastError=true)]
    static extern bool DeviceIoControl(SafeFileHandle file,uint code,IntPtr input,uint inSize,[Out] byte[] output,uint outSize,out uint returned,IntPtr overlapped);
    [StructLayout(LayoutKind.Sequential)]
    struct PropertyKey { public Guid Fmt; public uint Id; }
    [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern uint CM_Locate_DevNodeW(out uint node,string id,uint flags);
    [DllImport("cfgmgr32.dll",ExactSpelling=true)]
    static extern uint CM_Get_Parent(out uint parent,uint child,uint flags);
    [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern uint CM_Get_DevNode_PropertyW(uint node,ref PropertyKey key,out uint type,[Out] byte[] data,ref uint size,uint flags);
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]
    struct DisplayDevice {
        public uint Size;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)] public string Name;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)] public string Description;
        public uint Flags;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)] public string Id;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)] public string Key;
    }
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool EnumDisplayDevices(string name,uint index,ref DisplayDevice data,uint flags);
    public static bool Elevated(){
        using(WindowsIdentity id=WindowsIdentity.GetCurrent())return new WindowsPrincipal(id).IsInRole(WindowsBuiltInRole.Administrator);
    }
    [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern uint CM_Get_Device_ID_List_SizeW(out uint size,string filter,uint flags);
    [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern uint CM_Get_Device_ID_ListW(string filter,[Out] char[] buffer,uint size,uint flags);
    public static string FindUsbDevice(){
        const uint flags=0x101; // CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT
        for(int attempt=0;attempt<3;attempt++){
            uint size,rc=CM_Get_Device_ID_List_SizeW(out size,"USB",flags);
            if(rc!=0)throw new InvalidOperationException("CM_Get_Device_ID_List_SizeW: CR=0x"+rc.ToString("X8"));
            if(size<2)return null;
            if(size>1048576)throw new InvalidOperationException("Unexpected USB device list size");
            char[] buffer=new char[size];
            rc=CM_Get_Device_ID_ListW("USB",buffer,size,flags);
            if(rc==0x1A)continue; // CR_BUFFER_SMALL: device list changed
            if(rc!=0)throw new InvalidOperationException("CM_Get_Device_ID_ListW: CR=0x"+rc.ToString("X8"));
            var matches=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach(string id in new string(buffer).Split(new[]{'\0'},StringSplitOptions.RemoveEmptyEntries)){
                if(id.StartsWith("USB\\VID_303A&PID_4005&MI_00\\",StringComparison.OrdinalIgnoreCase)&&IsSillyUsb(id))matches.Add(id);
            }
            if(matches.Count>1)throw new InvalidOperationException("Multiple Silly Screens USB devices found; connect one.");
            foreach(string match in matches)return match;
            return null;
        }
        throw new InvalidOperationException("USB device list changed repeatedly");
    }
    public static bool IsSillyUsb(string id){
        if(String.IsNullOrEmpty(id)||id.IndexOf("VID_303A",StringComparison.OrdinalIgnoreCase)<0)return false;
        uint node;if(CM_Locate_DevNodeW(out node,id,0)!=0)return false;
        var key=new PropertyKey{Fmt=new Guid("540b947e-8b40-45bc-a8a2-6a0b894cbda2"),Id=4};
        for(int i=0;i<5;i++){
            byte[] b=new byte[1024];uint size=(uint)b.Length,type;
            if(CM_Get_DevNode_PropertyW(node,ref key,out type,b,ref size,0)==0&&type==0x12&&size<=b.Length){
                string desc=Encoding.Unicode.GetString(b,0,(int)size).TrimEnd('\0');
                if(desc.Equals("Silly Screens USB",StringComparison.OrdinalIgnoreCase)||desc.Equals("Video CDC",StringComparison.OrdinalIgnoreCase))return true;
            }
            uint parent;if(CM_Get_Parent(out parent,node,0)!=0)break;node=parent;
        }
        return false;
    }
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true,ExactSpelling=true)]
    static extern IntPtr LoadLibraryExW(string path,IntPtr file,uint flags);
    [DllImport("kernel32.dll",CharSet=CharSet.Ansi,SetLastError=true,ExactSpelling=true)]
    static extern IntPtr GetProcAddress(IntPtr module,string name);
    [DllImport("kernel32.dll",SetLastError=true,ExactSpelling=true)]
    static extern bool FreeLibrary(IntPtr module);
    void LoadCallback(){
        if(callbackModule!=IntPtr.Zero)return;
        if(IntPtr.Size!=8)throw new PlatformNotSupportedException("Native display requires Windows x64.");
        string folder=AppDomain.CurrentDomain.BaseDirectory;
        string path=Path.Combine(folder,"SillyScreensNativeCallback.dll");
        if(!File.Exists(path))path=Path.Combine(folder,"NativeDisplay","SillyScreensNativeCallback.dll");
        callbackModule=LoadLibraryExW(path,IntPtr.Zero,0x900);
        if(callbackModule==IntPtr.Zero)throw new Win32Exception(Marshal.GetLastWin32Error(),"Loading native callback: "+path);
        try{
            callbackAddress=GetProcAddress(callbackModule,"SillyScreensCreated");
            if(callbackAddress==IntPtr.Zero)throw new Win32Exception(Marshal.GetLastWin32Error(),"Native callback export missing");
            callbackContext=Marshal.AllocHGlobal(CallbackContextBytes);
            ResetCallback();
        }catch{ReleaseCallback();throw;}
    }
    void ResetCallback(){
        Marshal.Copy(new byte[CallbackContextBytes],0,callbackContext,CallbackContextBytes);
        Marshal.WriteInt32(callbackContext,int.MinValue);
    }
    void ReleaseCallback(){
        // SwDeviceClose must have returned before the context or module is freed.
        if(callbackContext!=IntPtr.Zero){Marshal.FreeHGlobal(callbackContext);callbackContext=IntPtr.Zero;}
        if(callbackModule!=IntPtr.Zero){FreeLibrary(callbackModule);callbackModule=IntPtr.Zero;callbackAddress=IntPtr.Zero;}
    }
    public void Attach(string parent){
        if(disposed)throw new ObjectDisposedException("NativeDisplay");
        if(readerOnly)throw new InvalidOperationException("Frame reader cannot enumerate a device.");
        if(CreatedDevice)return;
        if(!Elevated())throw new InvalidOperationException("Native display requires an administrator session for the development driver.");
        string hardware=bottomDisplay?BottomHardwareId:HardwareId;
        IntPtr inst=IntPtr.Zero,ids=IntPtr.Zero,desc=IntPtr.Zero;
        try{
            inst=Marshal.StringToHGlobalUni(hardware);ids=Marshal.StringToHGlobalUni(hardware+"\0\0");
            desc=Marshal.StringToHGlobalUni(bottomDisplay?"Silly Screens Bottom Display":"Silly Screens USB Display");
            // Match Microsoft IddSampleApp: use the default PDO security descriptor.
            // The installed INF independently restricts the driver frame interface to BA/SY/UD.
            CreateInfo info=new CreateInfo{Size=(uint)Marshal.SizeOf(typeof(CreateInfo)),Instance=inst,HardwareIds=ids,CompatibleIds=ids,Description=desc,Security=IntPtr.Zero,Capabilities=11};
            LoadCallback();ResetCallback();
            int hr=SwDeviceCreate(hardware,parent,ref info,0,IntPtr.Zero,callbackAddress,callbackContext,out device);
            EnumerationParent=parent;
            if(hr==unchecked((int)0x8007007E)||hr==unchecked((int)0x80070057)){
                int parentResult=hr;
                // Microsoft IddSampleApp uses the root parent. Keep USB presence
                // gating and handle lifetime in the host even in this fallback.
                device=IntPtr.Zero;ResetCallback();
                EnumerationParent=@"HTREE\ROOT\0";
                hr=SwDeviceCreate(hardware,EnumerationParent,ref info,0,IntPtr.Zero,callbackAddress,callbackContext,out device);
                if(hr<0){device=IntPtr.Zero;throw new COMException("SwDeviceCreate (default PDO security, cbSize="+info.Size+") USB parent failed 0x"+parentResult.ToString("X8")+"; root parent failed 0x"+hr.ToString("X8"),hr);}
            }
            if(hr<0){device=IntPtr.Zero;throw new COMException("SwDeviceCreate("+parent+") failed: 0x"+hr.ToString("X8"),hr);}
        }catch{if(device!=IntPtr.Zero){SwDeviceClose(device);device=IntPtr.Zero;}ReleaseCallback();throw;}finally{if(desc!=IntPtr.Zero)Marshal.FreeHGlobal(desc);if(ids!=IntPtr.Zero)Marshal.FreeHGlobal(ids);if(inst!=IntPtr.Zero)Marshal.FreeHGlobal(inst);}
    }
    public static string MonitorName(){return MonitorName(false);}
    public static string MonitorName(bool bottom){
        for(uint i=0;i<64;i++){
            DisplayDevice d=new DisplayDevice{Size=(uint)Marshal.SizeOf(typeof(DisplayDevice))};
            if(!EnumDisplayDevices(null,i,ref d,0))break;
            if((d.Flags&1)==0)continue;
            bool isBottom=(d.Description??"").IndexOf("Silly Screens Bottom",StringComparison.OrdinalIgnoreCase)>=0||(d.Id??"").IndexOf(BottomHardwareId,StringComparison.OrdinalIgnoreCase)>=0;
            bool isTop=(d.Description??"").IndexOf("Silly Screens",StringComparison.OrdinalIgnoreCase)>=0||(d.Id??"").IndexOf(HardwareId,StringComparison.OrdinalIgnoreCase)>=0;
            if(bottom?isBottom:(isTop&&!isBottom))return d.Name;
        }
        return null;
    }
    bool OpenInterface(){
        if(file!=null&&!file.IsInvalid&&!file.IsClosed)return true;
        Guid guid=bottomDisplay?BottomInterfaceId:TopInterfaceId;uint size;
        if(CM_Get_Device_Interface_List_SizeW(out size,ref guid,null,0)!=0||size<2||size>65536)return false;
        char[] names=new char[size];
        if(CM_Get_Device_Interface_ListW(ref guid,null,names,size,0)!=0)return false;
        foreach(string name in new string(names).Split(new[]{'\0'},StringSplitOptions.RemoveEmptyEntries)){
            SafeFileHandle f=CreateFile(name,0x80000000,3,IntPtr.Zero,3,0,IntPtr.Zero);
            if(!f.IsInvalid){file=f;return true;}f.Dispose();
        }
        return false;
    }
    public static bool ValidFrame(byte[] bytes,int count,out int w,out int h,out int stride){
        w=h=stride=0;if(bytes==null||count<Header||count>bytes.Length)return false;
        if(BitConverter.ToUInt32(bytes,0)!=0x31465353||BitConverter.ToUInt32(bytes,4)!=1)return false;
        uint uw=BitConverter.ToUInt32(bytes,8),uh=BitConverter.ToUInt32(bytes,12),us=BitConverter.ToUInt32(bytes,16);
        if(uw==0||uw>1280||uh==0||uh>768||us!=uw*4||count!=Header+(long)us*uh)return false;
        w=(int)uw;h=(int)uh;stride=(int)us;return true;
    }
    public Bitmap Capture(){
        lock(gate){
            if(disposed||(!readerOnly&&!CreatedDevice)||!OpenInterface())return null;
            uint n;if(!DeviceIoControl(file,ReadFrame,IntPtr.Zero,0,wire,(uint)wire.Length,out n,IntPtr.Zero)){
                int error=Marshal.GetLastWin32Error();
                if(error!=21){file.Dispose();file=null;}return null;
            }
            int w,h,stride;if(n>int.MaxValue||!ValidFrame(wire,(int)n,out w,out h,out stride))throw new InvalidOperationException("Invalid native display frame.");
            return DecodeFrame(wire,w,h,stride);
        }
    }
    static Bitmap DecodeFrame(byte[] bytes,int w,int h,int stride){
            Bitmap b=new Bitmap(w,h,PixelFormat.Format32bppRgb);
            try{
                BitmapData data=b.LockBits(new Rectangle(0,0,w,h),ImageLockMode.WriteOnly,PixelFormat.Format32bppRgb);
                try{for(int y=0;y<h;y++)Marshal.Copy(bytes,Header+y*stride,IntPtr.Add(data.Scan0,y*data.Stride),stride);}
                finally{b.UnlockBits(data);}
                return b;
            }catch{b.Dispose();throw;}
    }
    public void Dispose(){
        lock(gate){
            if(disposed)return;disposed=true;
            if(file!=null){file.Dispose();file=null;}
            if(device!=IntPtr.Zero){SwDeviceClose(device);device=IntPtr.Zero;}
            ReleaseCallback();
        }
    }
    public static void SelfTest(){
        if(IntPtr.Size==8&&(Marshal.SizeOf(typeof(CreateInfo))!=72||Marshal.OffsetOf(typeof(CreateInfo),"Instance").ToInt32()!=8||Marshal.OffsetOf(typeof(CreateInfo),"Capabilities").ToInt32()!=40||Marshal.OffsetOf(typeof(CreateInfo),"Security").ToInt32()!=64))throw new Exception("SW_DEVICE_CREATE_INFO x64 ABI mismatch");
        using(var owner=new NativeDisplay()){
            owner.LoadCallback();
            var invoke=(Created)Marshal.GetDelegateForFunctionPointer(owner.callbackAddress,typeof(Created));
            foreach(int n in new[]{0,1,200,511,512,700}){
                owner.ResetCallback();string id=new string('X',n);
                IntPtr p=Marshal.StringToHGlobalUni(id);
                try{invoke(IntPtr.Zero,unchecked((int)0x8007007E),owner.callbackContext,p);
                    if(owner.CreationResult!=unchecked((int)0x8007007E)||owner.InstanceId!=id.Substring(0,Math.Min(n,511)))throw new Exception("Native callback ABI test failed");
                }finally{Marshal.FreeHGlobal(p);}
            }
            owner.ResetCallback();invoke(IntPtr.Zero,0,owner.callbackContext,IntPtr.Zero);
            if(owner.CreationResult!=0||owner.InstanceId!="")throw new Exception("Native callback null instance test failed");
        }
        foreach(Size mode in new[]{new Size(1,1),new Size(640,480),new Size(800,480),new Size(1024,768),new Size(1280,768)}){
            byte[] b=new byte[Header+mode.Width*mode.Height*4];
            uint[] fields={0x31465353,1,(uint)mode.Width,(uint)mode.Height,(uint)mode.Width*4,7};
            for(int i=0;i<fields.Length;i++)Buffer.BlockCopy(BitConverter.GetBytes(fields[i]),0,b,i*4,4);
            int w,h,s;if(!ValidFrame(b,b.Length,out w,out h,out s)||w!=mode.Width||h!=mode.Height||s!=mode.Width*4)throw new Exception("native frame validation");
            if(ValidFrame(b,b.Length-1,out w,out h,out s)||ValidFrame(b,b.Length+1,out w,out h,out s))throw new Exception("invalid frame length accepted");
            b[Header]=19;b[Header+1]=73;b[Header+2]=231;int end=b.Length-4;b[end]=19;b[end+1]=73;b[end+2]=231;
            using(Bitmap bitmap=DecodeFrame(b,mode.Width,mode.Height,mode.Width*4)){
                Color pixel=bitmap.GetPixel(0,0),last=bitmap.GetPixel(mode.Width-1,mode.Height-1);
                if(pixel.R!=231||pixel.G!=73||pixel.B!=19||last.ToArgb()!=pixel.ToArgb())throw new Exception("native BGRA stride/orientation");
            }
            foreach(int field in new[]{0,1,2,3,4}){
                byte[] save=new byte[4];Buffer.BlockCopy(b,field*4,save,0,4);Array.Clear(b,field*4,4);
                if(ValidFrame(b,b.Length,out w,out h,out s))throw new Exception("invalid native header accepted");
                Buffer.BlockCopy(save,0,b,field*4,4);
            }
        }
    }
}
