using System;
using System.Collections.Generic;
using System.Collections.Concurrent;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Ports;
using System.Linq;
using System.Management;
using System.Reflection;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;
using System.CodeDom.Compiler;
using Microsoft.CSharp;

// The engine remains in Start-Stream.ps1, the single protocol source used by
// both this app and legacy command-line launchers. Only console I/O is adapted.
public static class GuiConsole {
    static readonly ConcurrentQueue<ConsoleKeyInfo> keys = new ConcurrentQueue<ConsoleKeyInfo>();
    public static readonly ConcurrentQueue<string> Messages = new ConcurrentQueue<string>();
    static volatile bool stopping;
    public static bool KeyAvailable { get { return stopping || !keys.IsEmpty; } }
    public static ConsoleKeyInfo ReadKey(bool intercept) {
        if (stopping) return new ConsoleKeyInfo('q', ConsoleKey.Q, false, false, false);
        ConsoleKeyInfo k;
        if (keys.TryDequeue(out k)) return k;
        return new ConsoleKeyInfo('\0', (ConsoleKey)0, false, false, false);
    }
    public static void WriteLine(string message) { Messages.Enqueue(message ?? ""); }
    public static void WriteLine(string format, params object[] args) {
        WriteLine(string.Format(CultureInfo.InvariantCulture, format, args));
    }
    public static void Key(ConsoleKey key) {
        if (!stopping) keys.Enqueue(new ConsoleKeyInfo('\0', key, false, false, false));
    }
    public static void Stop() { stopping = true; }
    public static bool Stopping { get { return stopping; } }
    public static void Reset() {
        ConsoleKeyInfo k;
        while (keys.TryDequeue(out k)) {}
        stopping = false;
    }
}
public static class EngineLoader {
    static string previousSource;
    static Type previousType;
    public static Type Load(string directory) {
        string source = File.ReadAllText(Path.Combine(directory, "Start-Stream.ps1"));
        const string start = "-TypeDefinition @'";
        int a = source.IndexOf(start, StringComparison.Ordinal);
        if (a < 0) throw new InvalidDataException("Streaming engine format changed; rebuild the GUI from Git.");
        a += start.Length;
        int b = source.IndexOf("\n'@", a, StringComparison.Ordinal);
        if (b < 0) throw new InvalidDataException("Streaming engine closing delimiter missing.");
        string code = source.Substring(a, b - a);
        if (code == previousSource && previousType != null) return previousType;
        code = Regex.Replace(code, @"\bConsole\.(?=WriteLine|KeyAvailable|ReadKey\b)", "GuiConsole.");
        using (var provider = new CSharpCodeProvider()) {
            var options = new CompilerParameters(
                new string[] {"System.dll","System.Core.dll","System.Drawing.dll","System.Windows.Forms.dll",Assembly.GetExecutingAssembly().Location});
            options.GenerateInMemory = true;
            options.GenerateExecutable = false;
            options.CompilerOptions = "/optimize+";
            CompilerResults result = provider.CompileAssemblyFromSource(options, code);
            if (result.Errors.HasErrors) {
                var errors = new List<string>();
                foreach (CompilerError error in result.Errors) if (!error.IsWarning) errors.Add(error.ToString());
                throw new InvalidDataException("Streaming engine compilation failed:\n" + string.Join("\n", errors.ToArray()));
            }
            Type t = result.CompiledAssembly.GetType("BrickCapture", true);
            if (t.GetMethod("RunBridge", new Type[] {typeof(string),typeof(uint),typeof(int),typeof(int),typeof(bool)}) == null)
                throw new InvalidDataException("Streaming engine interface changed; rebuild the GUI from Git.");
            previousSource = source.Substring(a,b-a); previousType = t;
            return t;
        }
    }
    public static void Set(Type t, string name, object value) {
        FieldInfo f = t.GetField(name, BindingFlags.Public | BindingFlags.Static);
        if (f == null || f.FieldType != value.GetType()) throw new InvalidDataException("Incompatible engine setting: "+name);
        f.SetValue(null,value);
    }
}
public sealed class MainWindow : Form {
    readonly string folder = AppDomain.CurrentDomain.BaseDirectory;
    readonly string prefs = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"SillyScreens","settings.txt");
    readonly ComboBox port = new ComboBox(), monitor = new ComboBox(), mode = new ComboBox(), dsResolution = new ComboBox();
    readonly Button displayModes = new Button();
    readonly CheckBox nativeMode=new CheckBox();
    readonly Dictionary<string,string> sillyPorts=new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
    NativeDisplay native;string nativeParent,nativePort;bool refreshing;int nativeRetryAt=Environment.TickCount;
    bool devicesDirty; int deviceRefreshAt;
    readonly NumericUpDown crtFps = new NumericUpDown(), dsFps = new NumericUpDown(), quality = new NumericUpDown(), budget = new NumericUpDown();
    readonly CheckBox cursor = new CheckBox(), stretch = new CheckBox(), remoteMouse = new CheckBox(), remoteAudio = new CheckBox(), remoteHid = new CheckBox();
    readonly Button start = new Button(), stop = new Button(), refresh = new Button(), copy = new Button(), clear = new Button();
    readonly Label status = new Label(), dsRate = new Label(), link = new Label(), memory = new Label(), timing = new Label(), path = new Label(), geometry = new Label();
    readonly TextBox log = new TextBox();
    readonly FlowLayoutPanel controls = new FlowLayoutPanel();
    readonly System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer();
    readonly List<string> monitorNames = new List<string>();
    readonly List<Control> locked = new List<Control>();
    readonly Dictionary<string,string> saved = new Dictionary<string,string>();
    Thread worker;
    volatile Type liveEngine;
    readonly NumericUpDown trackpadX=new NumericUpDown(),trackpadY=new NumericUpDown(),masterVolume=new NumericUpDown();
    readonly CheckBox drawing=new CheckBox(),bottomEnabled=new CheckBox(),bottomHotkey=new CheckBox();
    readonly Button bottomResolution=new Button();
    volatile NativeDisplay bottomNative;volatile bool bottomReady;int bottomStarted,observedToggle;
    string bottomParent;
    bool closePending;
    string dsValue = "--";
    public MainWindow() {
        Text = "Silly Screens | 3DS Streaming Deck"; StartPosition = FormStartPosition.CenterScreen;
        ClientSize = new Size(1180,840); MinimumSize = new Size(1050,780);
        Font = new Font("Segoe UI",9F); AutoScaleMode = AutoScaleMode.Font;
        BackColor = Color.FromArgb(24,26,30); ForeColor = Color.FromArgb(235,238,242);
        LoadPrefs();
        var layout = new TableLayoutPanel { Dock=DockStyle.Fill, Padding=new Padding(18), ColumnCount=1, RowCount=6 };
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute,56));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute,78));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute,224));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute,138));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute,68));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent,100));
        Controls.Add(layout);
        var header = new TableLayoutPanel { Dock=DockStyle.Fill, ColumnCount=2 };
        header.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,60));header.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,40));
        header.Controls.Add(new Label { Text="3DS STREAMING DECK",Font=new Font("Segoe UI",20,FontStyle.Bold),AutoSize=true,Margin=new Padding(0,3,0,0) },0,0);
        status.Text="Ready";status.Dock=DockStyle.Fill;status.TextAlign=ContentAlignment.MiddleRight;status.ForeColor=Color.FromArgb(149,203,255);header.Controls.Add(status,1,0);
        layout.Controls.Add(header,0,0);
        var config = Row();
        ConfigureCombo(port,115,true);ConfigureCombo(monitor,350,false);ConfigureCombo(mode,165,false);
        mode.Items.Add("3DS USB");mode.SelectedIndex=0;
        AddField(config,"USB port",port);AddField(config,"Source display",monitor);
        StyleButton(refresh,"Refresh",90);refresh.Click+=delegate { RefreshDevices(); };config.Controls.Add(refresh);
        StyleButton(displayModes,"Resolution...",112);displayModes.Click+=delegate { ChangeSourceResolution(); };config.Controls.Add(displayModes);
        layout.Controls.Add(config,0,1);
        var settings = Row(); settings.WrapContents=true;
        ConfigureCombo(dsResolution,110,false);dsResolution.Items.AddRange(new object[]{"400 x 240","320 x 192","200 x 120","240 x 144","280 x 168"});dsResolution.SelectedIndex=ClampInt(Read("dsResolution","2"),0,4,2);
        Number(crtFps,1,120,ClampInt(Read("crt","31"),1,120,31),70);
        Number(dsFps,1,60,ClampInt(Read("ds","60"),1,60,60),70);
        Number(quality,15,95,ClampInt(Read("quality","45"),15,95,45),70);
        Number(budget,500,10000,ClampInt(Read("budget","1500"),500,10000,1500),86);
        AddField(settings,"Render size",dsResolution);AddField(settings,"FPS limit",dsFps);AddField(settings,"JPEG quality",quality);AddField(settings,"Video kbps",budget);
        Number(trackpadX,10,400,ClampInt(Read("trackpadX","100"),10,400,100),84);Number(trackpadY,10,400,ClampInt(Read("trackpadY","100"),10,400,100),84);Number(masterVolume,0,400,ClampInt(Read("masterVolume","100"),0,400,100),92);
        trackpadX.Increment=5;trackpadY.Increment=5;masterVolume.Increment=10;
        AddField(settings,"Mouse X %",trackpadX);AddField(settings,"Mouse Y %",trackpadY);AddField(settings,"Master vol %",masterVolume);
        drawing.Text="Allow drawing";drawing.AutoSize=true;drawing.Margin=new Padding(0,26,8,0);drawing.Checked=Read("drawing","1")=="1";settings.Controls.Add(drawing);
        bottomEnabled.Text="Independent bottom display";bottomEnabled.AutoSize=true;bottomEnabled.Margin=new Padding(0,26,8,0);bottomEnabled.Checked=Read("bottomDisplay","0")=="1";settings.Controls.Add(bottomEnabled);
        bottomHotkey.Text="Allow START+SELECT toggle";bottomHotkey.AutoSize=true;bottomHotkey.Margin=new Padding(0,26,8,0);settings.Controls.Add(bottomHotkey);locked.Add(bottomHotkey);
        StyleButton(bottomResolution,"Bottom resolution",145);bottomResolution.Enabled=false;bottomResolution.Click+=delegate{string name=NativeDisplay.MonitorName(true);if(!String.IsNullOrEmpty(name))try{DisplayResolution.Show(this,name);}catch(Exception ex){status.Text=ex.Message;}};settings.Controls.Add(bottomResolution);
        bottomEnabled.CheckedChanged+=delegate{SyncBottom();};
        trackpadX.ValueChanged+=delegate{ApplyLiveSettings();};trackpadY.ValueChanged+=delegate{ApplyLiveSettings();};masterVolume.ValueChanged+=delegate{ApplyLiveSettings();};drawing.CheckedChanged+=delegate{ApplyLiveSettings();};
        cursor.Text="Cursor";cursor.Checked=Read("cursor","1")=="1";cursor.AutoSize=true;cursor.Margin=new Padding(8,26,8,0);
        stretch.Text="Stretch";stretch.Checked=Read("stretch","0")=="1";stretch.AutoSize=true;stretch.Margin=new Padding(0,26,8,0);
        settings.Controls.Add(cursor);settings.Controls.Add(stretch);remoteMouse.Text="Mouse / pen input";remoteMouse.AutoSize=true;remoteMouse.Margin=new Padding(0,26,8,0);settings.Controls.Add(remoteMouse);remoteAudio.Text="Stream PC audio";remoteAudio.AutoSize=true;remoteAudio.Margin=new Padding(0,26,8,0);settings.Controls.Add(remoteAudio);remoteHid.Text="Gamepad / keyboard";remoteHid.AutoSize=true;remoteHid.Margin=new Padding(0,26,8,0);settings.Controls.Add(remoteHid);
        Button gamingPreset=new Button();StyleButton(gamingPreset,"Low latency",110);gamingPreset.Click+=delegate { dsResolution.SelectedIndex=2;dsFps.Value=60;quality.Value=40;budget.Value=1200; };settings.Controls.Add(gamingPreset);locked.Add(gamingPreset);
        Button sharpPreset=new Button();StyleButton(sharpPreset,"Sharp gaming",110);sharpPreset.Click+=delegate { dsResolution.SelectedIndex=3;dsFps.Value=60;quality.Value=60;budget.Value=1800; };settings.Controls.Add(sharpPreset);locked.Add(sharpPreset);
        nativeMode.Text="Native USB display";nativeMode.AutoSize=true;nativeMode.Margin=new Padding(0,26,8,0);nativeMode.Checked=Read("nativeDisplay","1")=="1";settings.Controls.Add(nativeMode);locked.Add(nativeMode);
        nativeMode.CheckedChanged+=delegate{if(!refreshing)RefreshDevices();};
        port.SelectedIndexChanged+=delegate{if(!refreshing)SyncNative();};
        StyleButton(start,"Start",86);start.BackColor=Color.FromArgb(47,103,160);start.Click+=delegate { StartStream(); };settings.Controls.Add(start);
        StyleButton(stop,"Stop",86);stop.Enabled=false;stop.Click+=delegate { RequestStop(); };settings.Controls.Add(stop);
        layout.Controls.Add(settings,0,2);
        var stats = new TableLayoutPanel { Dock=DockStyle.Fill,ColumnCount=2,RowCount=5,BackColor=Color.FromArgb(34,37,43),Padding=new Padding(12) };
        stats.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,50));stats.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,50));
        for(int i=0;i<5;i++)stats.RowStyles.Add(new RowStyle(SizeType.Percent,20));
        Stat(stats,dsRate,"Display: -- FPS",0,0,true);stats.SetColumnSpan(dsRate,2);
        Stat(stats,link,"Connection: waiting",0,1,false);stats.SetColumnSpan(link,2);
        Stat(stats,memory,"S3 memory: --",0,2,false);Stat(stats,timing,"Timing: --",1,2,false);
        Stat(stats,path,"Frames: --",0,3,false);stats.SetColumnSpan(path,2);
        Stat(stats,geometry,"View: waiting for settings",0,4,false);stats.SetColumnSpan(geometry,2);
        layout.Controls.Add(stats,0,3);
        controls.Dock=DockStyle.Fill;controls.WrapContents=true;controls.Padding=new Padding(0,8,0,0);
        AddKey("Zoom +",ConsoleKey.Z);AddKey("Zoom -",ConsoleKey.X);AddKey("Left",ConsoleKey.LeftArrow);AddKey("Right",ConsoleKey.RightArrow);
        AddKey("Up",ConsoleKey.UpArrow);AddKey("Down",ConsoleKey.DownArrow);AddKey("Reset",ConsoleKey.R);AddKey("Save view",ConsoleKey.P);
        controls.Enabled=false;layout.Controls.Add(controls,0,4);
        var details = new TableLayoutPanel {Dock=DockStyle.Fill,ColumnCount=1,RowCount=2};
        details.RowStyles.Add(new RowStyle(SizeType.Absolute,35));details.RowStyles.Add(new RowStyle(SizeType.Percent,100));
        var bar=Row();bar.Controls.Add(new Label{Text="Connection diagnostics",AutoSize=true,Margin=new Padding(0,8,12,0)});
        StyleButton(copy,"Copy log",90);copy.Margin=new Padding(2);copy.Click+=delegate { if(log.TextLength>0)try{Clipboard.SetText(log.Text);}catch(Exception ex){status.Text=ex.Message;} };bar.Controls.Add(copy);
        StyleButton(clear,"Clear",70);clear.Margin=new Padding(2);clear.Click+=delegate { log.Clear(); };bar.Controls.Add(clear);details.Controls.Add(bar,0,0);
        log.Multiline=true;log.ReadOnly=true;log.Dock=DockStyle.Fill;log.WordWrap=false;log.ScrollBars=ScrollBars.Both;log.BackColor=Color.FromArgb(17,19,22);log.ForeColor=Color.FromArgb(204,211,220);log.Font=new Font("Consolas",9F);log.BorderStyle=BorderStyle.FixedSingle;
        details.Controls.Add(log,0,1);layout.Controls.Add(details,0,5);
        locked.AddRange(new Control[]{port,monitor,mode,refresh,displayModes,dsResolution,crtFps,dsFps,quality,budget,cursor,stretch,remoteMouse,remoteAudio,remoteHid});
        RefreshDevices();timer.Interval=150;timer.Tick+=delegate{ DrainLog();ApplyLiveSettings();CheckBottomToggle();
            if(native!=null&&nativePort!=null&&!SerialPort.GetPortNames().Contains(nativePort,StringComparer.OrdinalIgnoreCase)){if(worker!=null&&worker.IsAlive)RequestStop();DetachNative();devicesDirty=true;deviceRefreshAt=unchecked(Environment.TickCount+700);}
            if(devicesDirty&&(worker==null||!worker.IsAlive)&&unchecked(Environment.TickCount-deviceRefreshAt)>=0){devicesDirty=false;RefreshDevices();}
            if(native!=null&&native.CreationResult!=int.MinValue&&native.CreationResult<0){GuiConsole.WriteLine("Native monitor enumeration failed: 0x"+native.CreationResult.ToString("X8"));DetachNative();nativeRetryAt=unchecked(Environment.TickCount+5000);}
            if(nativeMode.Checked&&(worker==null||!worker.IsAlive))SelectNativeMonitor();SyncBottom();
        };timer.Start();
        FormClosing+=delegate(object sender,FormClosingEventArgs e){SavePrefs();if(worker!=null&&worker.IsAlive){closePending=true;e.Cancel=true;RequestStop();}else{DetachBottom();DetachNative();}};
    }
    static FlowLayoutPanel Row(){return new FlowLayoutPanel{Dock=DockStyle.Fill,WrapContents=false,Margin=new Padding(0)};}
    static void ConfigureCombo(ComboBox box,int width,bool editable){box.Width=width;box.DropDownStyle=editable?ComboBoxStyle.DropDown:ComboBoxStyle.DropDownList;}
    static void Number(NumericUpDown n,int min,int max,int value,int width){n.Minimum=min;n.Maximum=max;n.Value=value;n.Width=width;n.ThousandsSeparator=false;}
    static void AddField(FlowLayoutPanel panel,string name,Control c){
        var f=new FlowLayoutPanel {FlowDirection=FlowDirection.TopDown,WrapContents=false,Width=c.Width+8,Height=62,Margin=new Padding(0,0,8,0)};
        f.Controls.Add(new Label{Text=name,AutoSize=true,Margin=new Padding(0,0,0,4)});c.Margin=new Padding(0);f.Controls.Add(c);panel.Controls.Add(f);
    }
    static void StyleButton(Button b,string name,int width){b.Text=name;b.Width=width;b.Height=29;b.Margin=new Padding(2,20,2,0);b.FlatStyle=FlatStyle.Flat;b.BackColor=Color.FromArgb(53,58,67);b.ForeColor=Color.White;b.FlatAppearance.BorderSize=0;}
    void AddKey(string name,ConsoleKey key){var b=new Button();StyleButton(b,name,name.Length>6?84:64);b.Margin=new Padding(2);b.Click+=delegate{GuiConsole.Key(key);};controls.Controls.Add(b);}
    static void Stat(TableLayoutPanel t,Label l,string text,int col,int row,bool big){
        l.Text=text;l.Dock=DockStyle.Fill;l.TextAlign=ContentAlignment.MiddleLeft;l.AutoEllipsis=true;l.Font=new Font("Segoe UI",big?13F:9F,big?FontStyle.Bold:FontStyle.Regular);
        t.Controls.Add(l,col,row);
    }
    string Read(string key,string fallback){string v;return saved.TryGetValue(key,out v)?v:fallback;}
    static int ClampInt(string s,int min,int max,int fallback){int n;return int.TryParse(s,out n)?Math.Max(min,Math.Min(max,n)):fallback;}
    void LoadPrefs(){try{foreach(string line in File.ReadAllLines(prefs)){int i=line.IndexOf('=');if(i>0)saved[line.Substring(0,i)]=line.Substring(i+1);}}catch(IOException){}catch(UnauthorizedAccessException){}}
    Bitmap CaptureBottom(){NativeDisplay device=bottomNative;return bottomReady&&device!=null?device.Capture():null;}
    void DetachBottom(){bottomReady=false;NativeDisplay old=bottomNative;bottomNative=null;bottomParent=null;bottomResolution.Enabled=false;if(old!=null)old.Dispose();}
    void SyncBottom(){
        if(!bottomEnabled.Checked||!nativeMode.Checked||String.IsNullOrEmpty(nativeParent)){DetachBottom();return;}
        try{
            if(!NativeDisplay.Elevated())throw new InvalidOperationException("Run as administrator for the independent bottom display.");
            if(bottomNative==null||bottomParent!=nativeParent){
                DetachBottom();NativeDisplay device=new NativeDisplay(false,true);
                try{device.Attach(nativeParent);}catch{device.Dispose();throw;}
                bottomNative=device;bottomParent=nativeParent;bottomStarted=Environment.TickCount;
                GuiConsole.WriteLine("Creating independent bottom display; install the optional bottom driver and extend it in Windows Display Settings.");
            }
            int result=bottomNative.CreationResult;
            if(result!=int.MinValue&&result<0)throw new InvalidOperationException("Bottom enumeration failed: 0x"+result.ToString("X8"));
            bottomReady=result==0&&!String.IsNullOrEmpty(NativeDisplay.MonitorName(true));bottomResolution.Enabled=bottomReady;
            if(!bottomReady&&unchecked(Environment.TickCount-bottomStarted)>20000)throw new InvalidOperationException("Bottom display not active: install the optional driver, then extend it in Windows Display Settings.");
        }catch(Exception ex){DetachBottom();bottomEnabled.Checked=false;GuiConsole.WriteLine("Bottom display: "+ex.Message);status.Text=ex.Message;}
    }
    void CheckBottomToggle(){Type t=liveEngine;if(t==null)return;int n=(int)t.GetField("DualToggleCounter").GetValue(null);int change=unchecked(n-observedToggle);observedToggle=n;if((change&1)!=0&&bottomHotkey.Checked){bottomEnabled.Checked=!bottomEnabled.Checked;}}
    void ApplyLiveSettings(){Type t=liveEngine;if(t==null)return;EngineLoader.Set(t,"TrackpadX",(int)trackpadX.Value);EngineLoader.Set(t,"TrackpadY",(int)trackpadY.Value);EngineLoader.Set(t,"MasterVolume",(int)masterVolume.Value);EngineLoader.Set(t,"AllowDrawing",drawing.Checked);}
    void SavePrefs(){try{
        Directory.CreateDirectory(Path.GetDirectoryName(prefs));
        string device=monitor.SelectedIndex>=0&&monitor.SelectedIndex<monitorNames.Count?monitorNames[monitor.SelectedIndex]:"";
        File.WriteAllLines(prefs,new[]{"port="+port.Text,"monitor="+device,"trackpadX="+trackpadX.Value,"trackpadY="+trackpadY.Value,"masterVolume="+masterVolume.Value,"drawing="+(drawing.Checked?"1":"0"),"bottomDisplay="+(bottomEnabled.Checked?"1":"0"),"ds="+dsFps.Value,"dsResolution="+dsResolution.SelectedIndex,"quality="+quality.Value,"budget="+budget.Value,"cursor="+(cursor.Checked?"1":"0"),"stretch="+(stretch.Checked?"1":"0"),"nativeDisplay="+(nativeMode.Checked?"1":"0")});
    }catch(IOException){}catch(UnauthorizedAccessException){}}
    void DetachNative(){if(native!=null){native.Dispose();native=null;}nativeParent=nativePort=null;}
    void SyncNative(){
        if(!nativeMode.Checked){DetachNative();return;}
        if(worker!=null&&worker.IsAlive)return;
        string parent;if(!sillyPorts.TryGetValue(port.Text.Trim(),out parent)){DetachNative();return;}
        if(native!=null&&String.Equals(nativeParent,parent,StringComparison.OrdinalIgnoreCase))return;
        if(unchecked(Environment.TickCount-nativeRetryAt)<0)return;
        DetachNative();
        try{bool service=NativeDisplay.ServiceRunning();if(service&&sillyPorts.Count!=1)throw new InvalidOperationException("Connect exactly one Silly Screens S3 for native display.");native=new NativeDisplay(service);if(!service)native.Attach(parent);nativeParent=parent;nativePort=port.Text.Trim();GuiConsole.WriteLine(service?"Native display: Windows service owns monitor for "+nativePort:"Native display: creating monitor for "+nativePort);}
        catch(Exception e){DetachNative();nativeRetryAt=unchecked(Environment.TickCount+5000);GuiConsole.WriteLine("Native display unavailable: "+e.Message);status.Text="Native driver unavailable";}
    }
    void SelectNativeMonitor(){
        if(native==null)return;string name=NativeDisplay.MonitorName();if(String.IsNullOrEmpty(name))return;
        int index=monitorNames.IndexOf(name);if(index<0){devicesDirty=true;deviceRefreshAt=Environment.TickCount;return;}
        if(monitor.SelectedIndex!=index)monitor.SelectedIndex=index;
    }
    void RefreshDevices(){
        refreshing=true;try{
        string previous=port.Text; if(string.IsNullOrEmpty(previous))previous=Read("port","");
        string selected=monitor.SelectedIndex>=0&&monitor.SelectedIndex<monitorNames.Count?monitorNames[monitor.SelectedIndex]:Read("monitor","");
        port.Items.Clear();monitor.Items.Clear();monitorNames.Clear();
        string[] ports=SerialPort.GetPortNames();Array.Sort(ports,StringComparer.OrdinalIgnoreCase);port.Items.AddRange(ports);
        var esp=new List<string>();sillyPorts.Clear();
        try{using(var search=new ManagementObjectSearcher("SELECT DeviceID, PNPDeviceID, Name FROM Win32_SerialPort"))using(var results=search.Get()){
            foreach(ManagementObject dev in results){string id=Convert.ToString(dev["DeviceID"]);string pnp=Convert.ToString(dev["PNPDeviceID"]);if(pnp.IndexOf("VID_303A",StringComparison.OrdinalIgnoreCase)>=0&&ports.Contains(id,StringComparer.OrdinalIgnoreCase)){esp.Add(id);if(NativeDisplay.IsSillyUsb(pnp))sillyPorts[id]=pnp;}dev.Dispose();}
        }}catch(Exception ex){GuiConsole.WriteLine("USB device discovery: "+ex.Message);}
        // Some usbser devices are omitted from Win32_SerialPort. Match the PnP COM node too.
        if(nativeMode.Checked)try{using(var search=new ManagementObjectSearcher("SELECT Name, PNPDeviceID FROM Win32_PnPEntity WHERE Name LIKE '%(COM%'"))using(var results=search.Get()){
            foreach(ManagementObject dev in results){string name=Convert.ToString(dev["Name"]),pnp=Convert.ToString(dev["PNPDeviceID"]);Match m=Regex.Match(name,@"\((COM[0-9]+)\)$",RegexOptions.IgnoreCase);if(m.Success&&ports.Contains(m.Groups[1].Value,StringComparer.OrdinalIgnoreCase)&&NativeDisplay.IsSillyUsb(pnp))sillyPorts[m.Groups[1].Value]=pnp;dev.Dispose();}
        }}catch(Exception ex){GuiConsole.WriteLine("Native USB discovery: "+ex.Message);}
        port.Text=nativeMode.Checked&&sillyPorts.Count==1?sillyPorts.Keys.First():ports.Contains(previous,StringComparer.OrdinalIgnoreCase)?previous:esp.Count==1?esp[0]:ports.Length==1?ports[0]:"";
        SyncNative();
        int idx=-1,secondary=-1;Screen[] screens=Screen.AllScreens;
        for(int i=0;i<screens.Length;i++){Screen s=screens[i];monitorNames.Add(s.DeviceName);monitor.Items.Add(string.Format("{0}   {1} x {2}   {3}",s.DeviceName,s.Bounds.Width,s.Bounds.Height,s.Primary?"Primary":"Secondary"));if(s.DeviceName==selected)idx=i;if(!s.Primary&&secondary<0)secondary=i;}
        if(screens.Length>0)monitor.SelectedIndex=idx>=0?idx:secondary>=0?secondary:0;
        if(nativeMode.Checked)SelectNativeMonitor();
        }finally{refreshing=false;}
    }
    protected override void WndProc(ref Message m){base.WndProc(ref m);if(m.Msg==0x219||m.Msg==0x7E){devicesDirty=true;deviceRefreshAt=unchecked(Environment.TickCount+700);}}
    void ChangeSourceResolution(){if(monitor.SelectedIndex<0)return;string name=monitorNames[monitor.SelectedIndex];try{DisplayResolution.Show(this,name);RefreshDevices();}catch(Exception e){MessageBox.Show(this,e.Message,"Display resolution",MessageBoxButtons.OK,MessageBoxIcon.Warning);}}
    void StartStream(){
        if(worker!=null&&worker.IsAlive)return;
        string com=port.Text.Trim().ToUpperInvariant();if(!Regex.IsMatch(com,@"^COM[0-9]+$")||monitor.SelectedIndex<0){status.Text="Select USB port and monitor";return;}
        NativeDisplay direct=null;
        if(nativeMode.Checked){if(!NativeDisplay.Elevated()){status.Text="Run as administrator for development driver";return;}SyncNative();string name=NativeDisplay.MonitorName();if(native==null||String.IsNullOrEmpty(name)||monitorNames[monitor.SelectedIndex]!=name){status.Text="Native monitor not ready";GuiConsole.WriteLine("Native mode requires the installed IddCx driver, administrator rights and a connected Silly Screens USB device. No legacy capture fallback.");return;}direct=native;}
        string selectedNativeMonitor=direct==null?"":monitorNames[monitor.SelectedIndex];
        int monitorIndex=monitor.SelectedIndex,renderWidth=new[]{400,320,200,240,280}[dsResolution.SelectedIndex],cf=(int)crtFps.Value,df=(int)dsFps.Value,q=(int)quality.Value,kbps=(int)budget.Value;bool cur=cursor.Checked,st=stretch.Checked,mouse=remoteMouse.Checked,audio=remoteAudio.Checked,hid=remoteHid.Checked;
        if(hid&&MessageBox.Show(this,"Allow the connected 3DS to control the PC gamepad and keyboard? The local Wi-Fi is open; enable only in a trusted environment.","Enable 3DS input",MessageBoxButtons.YesNo,MessageBoxIcon.Warning)!=DialogResult.Yes)return;
        if(mouse&&MessageBox.Show(this,"The S3 Wi-Fi is open. Enable PC mouse control only in a trusted environment; a connected client can move/click your mouse. Continue?","Enable remote mouse",MessageBoxButtons.YesNo,MessageBoxIcon.Warning)!=DialogResult.Yes)return;
        int sx=(int)trackpadX.Value,sy=(int)trackpadY.Value,vol=(int)masterVolume.Value;bool draw=drawing.Checked,dualHotkey=bottomHotkey.Checked;
        if(dualHotkey&&MessageBox.Show(this,"Allow the connected 3DS to add or remove the optional bottom display using START+SELECT? Enable only on a trusted local network.","Bottom display shortcut",MessageBoxButtons.YesNo,MessageBoxIcon.Warning)!=DialogResult.Yes)return;
        SavePrefs();GuiConsole.Reset();dsRate.Text="Display: -- FPS";link.Text="Connection: opening USB";memory.Text="S3 memory: --";timing.Text="Timing: --";path.Text="Frames: --";geometry.Text="View: waiting for settings";status.Text="Starting";
        foreach(Control c in locked)c.Enabled=false;start.Enabled=false;stop.Enabled=true;controls.Enabled=true;
        worker=new Thread(delegate(){
            try {
                GuiConsole.WriteLine("Loading current Git checkout streaming engine...");
                Type t=EngineLoader.Load(folder);
                if(GuiConsole.Stopping)return;
                t.GetMethod("DPI").Invoke(null,null);
                t.GetField("NativeFrameSource").SetValue(null,direct==null?null:new Func<Bitmap>(direct.Capture));EngineLoader.Set(t,"NativeMonitorName",selectedNativeMonitor);
                GuiConsole.WriteLine(direct==null?"Source: existing Windows monitor":"Source: native IddCx frame interface (no desktop capture)");
                EngineLoader.Set(t,"Handheld",true);EngineLoader.Set(t,"HandheldOnly",true);
                EngineLoader.Set(t,"TrackpadX",sx);EngineLoader.Set(t,"TrackpadY",sy);EngineLoader.Set(t,"MasterVolume",vol);EngineLoader.Set(t,"AllowDrawing",draw);EngineLoader.Set(t,"AllowDualHotkey",dualHotkey);t.GetField("BottomFrameSource").SetValue(null,new Func<Bitmap>(CaptureBottom));observedToggle=(int)t.GetField("DualToggleCounter").GetValue(null);liveEngine=t;
                EngineLoader.Set(t,"HandheldHid",hid);EngineLoader.Set(t,"HandheldAudio",audio);EngineLoader.Set(t,"AllowHandheldMouse",mouse);EngineLoader.Set(t,"HandheldWidth",renderWidth);EngineLoader.Set(t,"HandheldFps",df);EngineLoader.Set(t,"HandheldQuality",q);EngineLoader.Set(t,"HandheldBudgetKbps",kbps);
                EngineLoader.Set(t,"ColorTest",false);EngineLoader.Set(t,"LegacyCapture",false);EngineLoader.Set(t,"ShowCursor",cur);EngineLoader.Set(t,"Window",2);EngineLoader.Set(t,"UseLaunchCaptureSettings",true);
                t.GetMethod("RunBridge").Invoke(null,new object[]{com,0xFAF84D98u,monitorIndex,cf,st});
            }catch(Exception ex){Exception inner=ex is TargetInvocationException&&ex.InnerException!=null?ex.InnerException:ex;GuiConsole.WriteLine("ERROR: "+inner);}
        });worker.IsBackground=true;worker.Start();
    }
    void RequestStop(){GuiConsole.Stop();status.Text="Stopping";stop.Enabled=false;controls.Enabled=false;}
    void DrainLog(){
        string line;int n=0;
        while(n++<250&&GuiConsole.Messages.TryDequeue(out line)){
            if(line.StartsWith("ACKed updates "))continue;
            if(log.TextLength>160000)log.Text=log.Text.Substring(log.TextLength-100000);
            log.AppendText(DateTime.Now.ToString("HH:mm:ss")+"  "+line+Environment.NewLine);
            if(line.StartsWith("3DS displayed ")){dsValue=line.Substring(14).Trim();dsRate.Text="3DS: "+dsValue;double fps;if(double.TryParse(dsValue.Split(' ')[0],NumberStyles.Float,CultureInfo.InvariantCulture,out fps)&&fps>0)status.Text="Streaming";}
            else if(line.StartsWith("3DS TCP ")){link.Text=line;status.Text=line.EndsWith("DISCONNECTED")?"Waiting for 3DS":"3DS connected";}
            else if(line.StartsWith("3DS S3 |"))link.Text=line;
            else if(line.StartsWith("S3 memory |"))memory.Text=line.Split('|')[1].Trim();
            else if(line.StartsWith("3DS timing |"))timing.Text=line.Replace("3DS timing | ","");
            else if(line.StartsWith("3DS path totals"))path.Text=line.Substring(line.IndexOf('|')+1).Trim();
            else if(line.StartsWith("Zoom "))geometry.Text=line;
            else if(line.StartsWith("Link interrupted")||line.StartsWith("Link timed out")||line.StartsWith("USB port unavailable")){status.Text="Reconnecting";link.Text=line;dsRate.Text="Display: -- FPS";}
            else if(line.StartsWith("ERROR:")){status.Text="Error";link.Text=line.Split('\n')[0];}
            else if(line.StartsWith("Waiting for S3"))status.Text="Connecting";
        }
        if(worker!=null&&!worker.IsAlive){liveEngine=null;worker=null;foreach(Control c in locked)c.Enabled=true;start.Enabled=true;stop.Enabled=false;controls.Enabled=false;if(status.Text!="Error")status.Text="Stopped";if(closePending)Close();}
    }
}
public static class SillyScreensProgram {
    [System.Runtime.InteropServices.DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    [STAThread] public static int Main(string[] args) {
        if(args.Length>0&&args[0]=="--self-test"){
            try{NativeDisplay.SelfTest();Type t=EngineLoader.Load(AppDomain.CurrentDomain.BaseDirectory);EngineLoader.Set(t,"UseLaunchCaptureSettings",true);t.GetMethod("QuantSelfTest").Invoke(null,null);t.GetMethod("InputAudioSelfTest").Invoke(null,null);GuiConsole.Reset();GuiConsole.Key(ConsoleKey.Z);if(!GuiConsole.KeyAvailable||GuiConsole.ReadKey(true).Key!=ConsoleKey.Z||GuiConsole.KeyAvailable)throw new Exception("GUI command queue failed");GuiConsole.Stop();if(!GuiConsole.KeyAvailable||GuiConsole.ReadKey(true).Key!=ConsoleKey.Q)throw new Exception("GUI stop failed");GuiConsole.Reset();if(GuiConsole.KeyAvailable)throw new Exception("GUI reset failed");return 0;}
            catch(Exception ex){File.WriteAllText(Path.Combine(Path.GetTempPath(),"SillyScreens-self-test-error.txt"),ex.ToString());return 1;}
        }
        bool created;
        using(var mutex=new Mutex(true,"Local\\SillyScreens.Windows",out created)){
            if(!created){MessageBox.Show("Silly Screens is already running.","Silly Screens");return 1;}
            try{SetProcessDPIAware();}catch{} Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new MainWindow());return 0;
        }
    }
}


// Windows' own display mode enumeration; no invented unsupported resolutions.
public static class DisplayResolution {
    [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential,CharSet=System.Runtime.InteropServices.CharSet.Unicode)]
    struct DevMode {
        [System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.ByValTStr,SizeConst=32)] public string device;
        public short spec,driver,size,extra; public int fields;
        public int x,y,orientation,fixedOutput;
        public short color,duplex,yResolution,ttOption,collate;
        [System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.ByValTStr,SizeConst=32)] public string form;
        public short logPixels;
        public int bits,width,height,flags,frequency,icmMethod,icmIntent,mediaType,ditherType,reserved1,reserved2,panningWidth,panningHeight;
    }
    [System.Runtime.InteropServices.DllImport("user32.dll",CharSet=System.Runtime.InteropServices.CharSet.Unicode)]
    static extern bool EnumDisplaySettings(string device,int index,ref DevMode mode);
    [System.Runtime.InteropServices.DllImport("user32.dll",CharSet=System.Runtime.InteropServices.CharSet.Unicode)]
    static extern int ChangeDisplaySettingsEx(string device,ref DevMode mode,IntPtr hwnd,uint flags,IntPtr param);
    static DevMode NewMode(){var d=new DevMode();d.size=(short)System.Runtime.InteropServices.Marshal.SizeOf(typeof(DevMode));return d;}
    static int Apply(string name,DevMode mode,uint flags){return ChangeDisplaySettingsEx(name,ref mode,IntPtr.Zero,flags,IntPtr.Zero);}
    static string Describe(DevMode d){return d.width+" x "+d.height+"  @ "+d.frequency+" Hz";}
    public static void Show(Form owner,string device){
        DevMode original=NewMode();if(!EnumDisplaySettings(device,-1,ref original))throw new Exception("Cannot read current display mode.");
        var modes=new List<DevMode>();var names=new HashSet<string>();
        for(int i=0;i<4096;i++){DevMode d=NewMode();if(!EnumDisplaySettings(device,i,ref d))break;
            if(d.bits!=original.bits||d.width<1||d.height<1||d.orientation!=original.orientation)continue;
            if(names.Add(Describe(d)))modes.Add(d);
        }
        modes.Sort(delegate(DevMode a,DevMode b){int c=a.width.CompareTo(b.width);if(c!=0)return c;c=a.height.CompareTo(b.height);return c!=0?c:a.frequency.CompareTo(b.frequency);});
        if(modes.Count==0)throw new Exception("No compatible display modes reported by Windows.");
        using(var f=new Form{Text="Source display resolution",StartPosition=FormStartPosition.CenterParent,FormBorderStyle=FormBorderStyle.FixedDialog,ClientSize=new Size(380,155),MaximizeBox=false,MinimizeBox=false}){
            var label=new Label{Text=device+" — current "+Describe(original),AutoSize=true,Left=12,Top=15};f.Controls.Add(label);
            var list=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList,Left=12,Top=45,Width=354};f.Controls.Add(list);
            foreach(var d in modes)list.Items.Add(Describe(d));list.SelectedIndex=Math.Max(0,modes.FindIndex(d=>Describe(d)==Describe(original)));
            var ok=new Button{Text="Apply",DialogResult=DialogResult.OK,Left=202,Top=100,Width=78};var cancel=new Button{Text="Cancel",DialogResult=DialogResult.Cancel,Left=288,Top=100,Width=78};
            f.Controls.Add(ok);f.Controls.Add(cancel);f.AcceptButton=ok;f.CancelButton=cancel;
            if(f.ShowDialog(owner)!=DialogResult.OK)return;
            DevMode next=modes[list.SelectedIndex];if(Describe(next)==Describe(original))return;
            // Only change resolution/refresh/color depth; preserve orientation and desktop placement.
            next.fields=0x00040000|0x00080000|0x00100000|0x00400000;original.fields=next.fields;
            if(Apply(device,next,2)!=0)throw new Exception("Windows rejected this display mode (CDS_TEST).");
            if(Apply(device,next,0)!=0)throw new Exception("Windows could not apply this display mode.");
            bool keep=false;
            try{
                using(var confirm=new Form{Text="Confirm resolution",StartPosition=FormStartPosition.CenterScreen,TopMost=true,FormBorderStyle=FormBorderStyle.FixedDialog,ClientSize=new Size(330,115),MaximizeBox=false,MinimizeBox=false})
                using(var timer=new System.Windows.Forms.Timer{Interval=1000}){
                    int left=15;var prompt=new Label{Text="Keep this resolution? Reverting in 15 s.",Left=12,Top=15,AutoSize=true};
                    var yes=new Button{Text="Keep",DialogResult=DialogResult.OK,Left=150,Top=62,Width=78};var no=new Button{Text="Revert",DialogResult=DialogResult.Cancel,Left=236,Top=62,Width=78};
                    confirm.Controls.Add(prompt);confirm.Controls.Add(yes);confirm.Controls.Add(no);confirm.AcceptButton=yes;confirm.CancelButton=no;
                    timer.Tick+=delegate{if(--left<=0){confirm.DialogResult=DialogResult.Cancel;confirm.Close();}else prompt.Text="Keep this resolution? Reverting in "+left+" s.";};
                    timer.Start();keep=confirm.ShowDialog()==DialogResult.OK;timer.Stop();
                }
                if(keep&&Apply(device,next,1)!=0){keep=false;throw new Exception("Could not save the display mode.");}
            }finally{if(!keep)Apply(device,original,0);}
        }
    }
}
