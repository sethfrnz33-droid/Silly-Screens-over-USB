using System;
using System.ServiceProcess;
using System.Threading;

// Windows owns this service; it only enumerates the physical USB device's
// native IddCx monitor. It does not read display pixels, accept network
// traffic, open COM ports, or launch interactive programs as SYSTEM.
internal sealed class NativeDisplayService : ServiceBase {
    public const string Name="SillyScreensDisplayHost";
    readonly ManualResetEvent stop=new ManualResetEvent(false);
    Thread worker;
    public NativeDisplayService(){ServiceName=Name;CanStop=true;CanShutdown=true;AutoLog=true;}
    protected override void OnStart(string[] args){
        stop.Reset();
        worker=new Thread(Run);worker.IsBackground=true;worker.Start();
    }
    protected override void OnStop(){stop.Set();if(worker!=null)worker.Join(10000);worker=null;}
    protected override void OnShutdown(){OnStop();}
    void Run(){
        NativeDisplay monitor=null;string current=null,lastError=null;bool reported=false;
        try{
            while(!stop.WaitOne(0)){
                try{
                    string present=NativeDisplay.FindUsbDevice();
                    if(!String.Equals(present,current,StringComparison.OrdinalIgnoreCase)){
                        if(monitor!=null){monitor.Dispose();monitor=null;}
                        current=null;reported=false;
                        if(present!=null){
                            monitor=new NativeDisplay();
                            monitor.Attach(present);current=present;
                            try{EventLog.WriteEntry("Software device creation requested for "+present+" using "+monitor.EnumerationParent);}catch{}
                        }
                    }
                    if(monitor!=null&&monitor.CreationResult!=int.MinValue&&monitor.CreationResult<0)
                        throw new InvalidOperationException("Native monitor creation failed: 0x"+monitor.CreationResult.ToString("X8"));
                    if(monitor!=null&&!reported&&monitor.CreationResult==0){reported=true;try{EventLog.WriteEntry("Software device enumerated: "+monitor.InstanceId);}catch{}}
                    lastError=null;
                }catch(Exception e){
                    if(monitor!=null){monitor.Dispose();monitor=null;}current=null;
                    if(lastError!=e.Message){lastError=e.Message;try{EventLog.WriteEntry(e.ToString(),System.Diagnostics.EventLogEntryType.Error);}catch{}}
                }
                if(stop.WaitOne(lastError==null?1000:5000))break;
            }
        }finally{if(monitor!=null)monitor.Dispose();}
    }
    static int Main(string[] args){
        if(args.Length==1&&args[0]=="--probe"){
            try{
                string usb=NativeDisplay.FindUsbDevice();if(usb==null)throw new InvalidOperationException("Silly Screens USB device not detected");
                using(var m=new NativeDisplay()){
                    m.Attach(usb);Console.WriteLine("Requested parent: "+m.EnumerationParent);
                    for(int i=0;i<100&&m.CreationResult==int.MinValue;i++)Thread.Sleep(100);
                    Console.WriteLine("Callback: 0x"+m.CreationResult.ToString("X8")+" | Device: "+m.InstanceId);
                    if(m.CreationResult!=0)return 1;
                    Console.WriteLine("Holding monitor for 15 seconds");Thread.Sleep(15000);return 0;
                }
            }catch(Exception e){Console.Error.WriteLine(e);return 1;}
        }
        ServiceBase.Run(new NativeDisplayService());return 0;
    }
}
