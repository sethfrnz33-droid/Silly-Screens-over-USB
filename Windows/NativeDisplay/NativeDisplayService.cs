using System;
using System.Collections.Generic;
using System.IO.Ports;
using System.Linq;
using System.Management;
using System.ServiceProcess;
using System.Text.RegularExpressions;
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
    static string FindUsb(){
        var ids=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var ports=new HashSet<string>(SerialPort.GetPortNames(),StringComparer.OrdinalIgnoreCase);
        using(var search=new ManagementObjectSearcher("SELECT Name,PNPDeviceID FROM Win32_PnPEntity WHERE Name LIKE '%(COM%'"))
        using(var results=search.Get()){
            foreach(ManagementObject dev in results)using(dev){
                string name=Convert.ToString(dev["Name"]),pnp=Convert.ToString(dev["PNPDeviceID"]);
                Match m=Regex.Match(name,@"\((COM[0-9]+)\)$",RegexOptions.IgnoreCase);
                if(m.Success&&ports.Contains(m.Groups[1].Value)&&NativeDisplay.IsSillyUsb(pnp))ids.Add(pnp);
            }
        }
        // Multiple devices require explicit association, never select an arbitrary
        // source or reuse one display's frame interface for another device.
        return ids.Count==1?ids.First():null;
    }
    void Run(){
        NativeDisplay monitor=null;string current=null,lastError=null;
        try{
            while(!stop.WaitOne(0)){
                try{
                    string present=FindUsb();
                    if(!String.Equals(present,current,StringComparison.OrdinalIgnoreCase)){
                        if(monitor!=null){monitor.Dispose();monitor=null;}
                        current=null;
                        if(present!=null){
                            monitor=new NativeDisplay();
                            monitor.Attach(present);current=present;
                        }
                    }
                    if(monitor!=null&&monitor.CreationResult!=int.MinValue&&monitor.CreationResult<0)
                        throw new InvalidOperationException("Native monitor creation failed: 0x"+monitor.CreationResult.ToString("X8"));
                    lastError=null;
                }catch(Exception e){
                    if(monitor!=null){monitor.Dispose();monitor=null;}current=null;
                    if(lastError!=e.Message){lastError=e.Message;try{EventLog.WriteEntry(e.Message,System.Diagnostics.EventLogEntryType.Error);}catch{}}
                }
                if(stop.WaitOne(lastError==null?1000:5000))break;
            }
        }finally{if(monitor!=null)monitor.Dispose();}
    }
    static void Main(){ServiceBase.Run(new NativeDisplayService());}
}
