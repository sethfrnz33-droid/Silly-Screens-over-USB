param([string]$ComPort="", [int]$Monitor=-1, [ValidateRange(1,120)][int]$Fps=75, [switch]$NoCursor, [switch]$Stretch, [switch]$Extended, [switch]$ColorTest, [switch]$LegacyCapture, [switch]$SingleChunk, [switch]$SelfTest, [switch]$UsbTest, [switch]$Handheld, [switch]$HandheldOnly, [ValidateRange(1,60)][int]$HandheldFps=60, [ValidateRange(15,95)][int]$HandheldQuality=65, [ValidateRange(500,10000)][int]$HandheldBudgetKbps=3000, [ValidateRange(1,2)][int]$Window=2, [ValidateRange(0.5,2.5)][double]$Gamma=1.25)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing,System.Windows.Forms
Add-Type -ReferencedAssemblies System.Drawing,System.Windows.Forms -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Windows.Forms;
using System.Runtime.InteropServices;
using System.Net.Sockets;
using System.IO;
using System.IO.Ports;
using System.Diagnostics;
using System.Threading;
using System.Collections.Generic;
public static class BrickCapture {
  public static bool ColorTest=false;
  public static bool Handheld=false,HandheldOnly=false;
  public static int HandheldFps=60,HandheldQuality=65,HandheldBudgetKbps=3000;
  public static bool AllowHandheldMouse=false,HandheldAudio=false,HandheldHid=false;
  public static volatile bool AllowDrawing=true,AllowDualHotkey=false;
  public static volatile int DualToggleCounter=0;
  static int lastDualToken=-1;static long lastDualAt=0;
  public static Func<Bitmap> BottomFrameSource=null;
  public static volatile int TrackpadX=100,TrackpadY=100,MasterVolume=100;
  static readonly object drawingGate=new object();static Rectangle drawingSource,drawingTarget;static int drawingW,drawingH;
  static volatile bool dsAudioOnline=false;
  public static int HandheldWidth=400; // R58: 400/320/280/240/200
  static volatile bool dsConnected=false;
  static uint dsSeq=0,dsPending=0,dsCredit=0,dsUsedCredit=0;
  static uint psramFlags=0,clientTiming=0,sendTiming=0;
  static uint psramKiB=0,psramTotalKiB=0,crtQueued=0,crtQueuePeak=0,s3Reset=0;
  static bool creditKnown=false,memKnown=false;
  static uint dsStage=0,dsStations=0,dsFailure=0,dsPeer=0,dsRequests=0,dsReceived=0,dsPublished=0,dsDelivered=0,dsDecoded=0,dsBad=0,dsLastSeq=0;
  static uint netFlags=0,netLeases=0,netIP=0,netDNS=0,netHTTP=0;
  static int dsErr=0;static bool dsDiag=false;static long dsDiagAt=0;
  static string[] DsStages={"off","starting listener","listening on TCP 4778","TCP connected","waiting for JPEG","sending JPEG","JPEG sent","listener error"};
  static string[] DsFailures={"none","socket","bind","listen","accept/select","client closed","recv","send","idle timeout","bad command"};
  static string DsName(string[] names,uint index){return index<(uint)names.Length?names[(int)index]:"unknown "+index;}
  static string DsIP(uint ip){return ip==0?"none":String.Format("{0}.{1}.{2}.{3}",ip>>24,(ip>>16)&255,(ip>>8)&255,ip&255);}
  static long dsCaptured=0,dsSkipped=0;static int dsJpegSize=0,dsActualQuality=65;
  static volatile int dsObservedFps=30;
  static int dsBytes=0,dsUploaded=0;static long dsSentAt=0,dsLastUpload=0;
  const int MaxJpeg=24576;
  public static bool LegacyCapture=false;
  public static Func<Bitmap> NativeFrameSource=null;
  public static string NativeMonitorName="";
  static Screen SelectedScreen(int monitor){Screen[] screens=Screen.AllScreens;if(NativeFrameSource!=null){foreach(Screen screen in screens)if(screen.DeviceName==NativeMonitorName)return screen;throw new IOException("Native monitor disconnected");}if(monitor<0||monitor>=screens.Length)throw new ArgumentException("Invalid monitor index");return screens[monitor];}
  static bool ReadNative(Graphics graphics,Rectangle target){using(Bitmap frame=NativeFrameSource()){if(frame==null)return false;graphics.DrawImage(frame,target,new Rectangle(0,0,frame.Width,frame.Height),GraphicsUnit.Pixel);return true;}}
  public static volatile bool ShowCursor=true;
  // The GUI owns its explicit FPS/cursor controls; legacy launchers still restore both from NVS.
  public static bool UseLaunchCaptureSettings=false;
  public static int Window=2;
  public static volatile int CaptureFps=75;
  public static double Gamma=1.25;
  sealed class Geometry {
    public readonly int Zoom,X,Y;
    public Geometry(int zoom,int x,int y){Zoom=zoom;X=x;Y=y;}
  }
  static volatile Geometry View=new Geometry(100,0,0);
  static int Clamp(int v,int lo,int hi){return Math.Max(lo,Math.Min(hi,v));}
  static Rectangle ApplyGeometry(Rectangle basis,Geometry view,int width,int height){
    int w=Math.Max(1,(int)Math.Round(basis.Width*view.Zoom/100.0));
    int h=Math.Max(1,(int)Math.Round(basis.Height*view.Zoom/100.0));
    return new Rectangle(basis.Left+(basis.Width-w)/2+(int)Math.Round(view.X*width/256.0),basis.Top+(basis.Height-h)/2+(int)Math.Round(view.Y*height/192.0),w,h);
  }
  [StructLayout(LayoutKind.Sequential)] struct CursorInfo {
    public int cbSize; public int flags; public IntPtr hCursor; public int x; public int y;
  }
  [DllImport("user32.dll", SetLastError=true)] static extern bool GetCursorInfo(ref CursorInfo ci);
  // High-contrast custom arrow, with hotspot at the upper-left tip.
  // Render AFTER resampling so no dither or bilinear filtering erases it.
  static readonly string[] CursorMask={
    "B", "BB", "BWB", "BWWB", "BWWWB", "BWWWWB", "BWWWWWB",
    "BWWWWWWB", "BWWWWWWWB", "BWWBBBBBBB", "BWBBWB", "BB.BWWB",
    "B..BWWB", "....BWWB", "....BWWB", ".....BB"
  };
  static void DrawCursor(byte[] pixels,Rectangle source,Rectangle target,int W,int H){
    if(!ShowCursor)return;
    CursorInfo ci=new CursorInfo();ci.cbSize=Marshal.SizeOf(typeof(CursorInfo));
    if(!GetCursorInfo(ref ci)||(ci.flags&1)==0||(ci.flags&2)!=0||!source.Contains(ci.x,ci.y))return;
    int x0=target.Left+(int)((long)(ci.x-source.Left)*target.Width/source.Width);
    int y0=target.Top+(int)((long)(ci.y-source.Top)*target.Height/source.Height);
    Rectangle clip=Rectangle.Intersect(target,new Rectangle(0,0,W,H));
    for(int y=0;y<CursorMask.Length;y++){
      int scaleY=H>=288?2:1;int start=y0+y*scaleY,end=start+scaleY;
      for(int x=0;x<CursorMask[y].Length;x++){
        char c=CursorMask[y][x];int xx=x0+x;if(c=='.'||xx<clip.Left||xx>=clip.Right)continue;
        for(int yy=start;yy<end;yy++){
          if(yy<clip.Top||yy>=clip.Bottom)continue;
          int p=(yy*W+xx)*4;byte v=c=='W'?(byte)255:(byte)0;
          pixels[p]=pixels[p+1]=pixels[p+2]=v;
        }
      }
    }
  }
  static readonly int[] Widths={256,192,160,128,256,256}, Heights={192,144,120,96,384,288};
  static volatile int Mode=4;
  static int ModeCount=6;
  static volatile int Profile=1;
  // 0 = 4 codes, 1 = 3 codes (0,2,3), 2 = 2 codes (0,3).
  // Bias widens black/white bands; deadband holds the prior level around boundaries.
  sealed class Quantizer {
    public readonly int Mode,Bias,Dead;
    public readonly int[] Codes,Thresholds;
    readonly byte[] Lookup=new byte[1280];
    public Quantizer(int mode,int bias,int dead){
      Mode=mode;Bias=bias;Dead=dead;
      Codes=mode==0?new int[]{0,1,2,3}:mode==1?new int[]{0,2,3}:new int[]{0,3};
      Thresholds=mode==0?new int[]{43+bias,128,213-bias}:mode==1?new int[]{85+bias,213-bias}:new int[]{128};
      for(int prior=0;prior<5;prior++)for(int v=0;v<256;v++)Lookup[prior*256+v]=Calculate(v,(byte)prior);
    }
    public byte Map(int value,byte prior){return Lookup[(prior<4?prior:4)*256+value];}
    byte Calculate(int value,byte prior){
      if(value==0)return 0;if(value==255)return 3;
      int level=0;while(level<Thresholds.Length&&value>=Thresholds[level])level++;
      int old=-1;for(int i=0;i<Codes.Length;i++)if(Codes[i]==prior){old=i;break;}
      if(old>=0&&Dead>0){
        level=old;
        while(level<Thresholds.Length&&value>=Thresholds[level]+Dead)level++;
        while(level>0&&value<Thresholds[level-1]-Dead)level--;
      }
      return (byte)Codes[level];
    }
  }
  static volatile Quantizer Quant=new Quantizer(0,10,10);
  static readonly Quantizer TestQuant=new Quantizer(0,0,0);
  public static void QuantSelfTest(){
    int cases=0;
    for(int mode=0;mode<3;mode++)for(int bias=0;bias<=40;bias+=5)for(int dead=0;dead<=40;dead+=5){
      var q=new Quantizer(mode,bias,dead);
      for(int prior=0;prior<5;prior++){
        int last=-1;
        for(int v=0;v<256;v++){
          int result=q.Map(v,(byte)prior);
          if(Array.IndexOf(q.Codes,result)<0||result<last||(v==0&&result!=0)||(v==255&&result!=3))throw new Exception("Quantizer invalid output");
          last=result;cases++;
        }
      }
    }
    var normal=new Quantizer(0,0,0);for(int v=0;v<256;v++)if(normal.Map(v,255)!=(v+42)/85)throw new Exception("Legacy quantizer mismatch");
    var stable=new Quantizer(0,0,10);if(stable.Map(45,0)!=0||stable.Map(53,0)!=1||stable.Map(38,1)!=1||stable.Map(32,1)!=0)throw new Exception("Deadband mismatch");
    Console.WriteLine("PASS {0} quantizer cases, endpoints, legacy mapping, deadband",cases);
  }
  static int QuantFlags(Quantizer q){return (q.Mode<<9)|((q.Bias/5)<<11)|((q.Dead/5)<<15);}

  static readonly string[] Profiles={"Neutral","Vivid","Deep","High contrast"};
  const int MaxWire=73844, MaxOutstanding=44000;
  static int ModeForSize(int n){for(int i=0;i<Widths.Length;i++)if(Widths[i]*Heights[i]*3/4==n)return i;throw new IOException("Invalid frame size");}
  static bool dirty=false;static long changedAt;
  static double usbWriteMs;static int sentFrames;
  static double crtParse=-1,crtRender=-1;static int tcpBusy=-1,queuePeak=-1,crtRssi=0,crtHeap=-1,s3Heap=-1,s3MinHeap=-1;
  [DllImport("kernel32.dll")] static extern IntPtr GetStdHandle(int n);
  [DllImport("kernel32.dll")] static extern bool GetConsoleMode(IntPtr h,out uint mode);
  [DllImport("kernel32.dll")] static extern bool SetConsoleMode(IntPtr h,uint mode);
  [DllImport("winmm.dll")] static extern uint timeBeginPeriod(uint period);
  [DllImport("winmm.dll")] static extern uint timeEndPeriod(uint period);
  static long NowMs(){return Stopwatch.GetTimestamp()*1000/Stopwatch.Frequency;}
  static void Help(){if(HandheldOnly){Console.WriteLine("3DS 400x240 | WASD/arrows move | Z/X zoom | R reset | C cursor | P save | Q quit");return;}Console.WriteLine("1=256x192 | 2=192x144 | 3=160x120 | 4=128x96"+(ModeCount==6?" | 5=256x384 | 6=256x288":" (receiver limited to 256x192)")+" | F=next resolution\nWASD/arrows move | Shift=fine | Z/X or PgUp/PgDn zoom | R reset | G gamma | B colour profile | C cursor\n+/- or E/V FPS | T=120 FPS cap | P save | H help | Q quit | focus this console\nN palette 64/27/8 | U/J wider/narrower endpoint bands | K/L deadband up/down | M reset quantizer");}

  [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
  public static void DPI() { try { SetProcessDPIAware(); } catch {} }
  static volatile byte[] Tone=BuildTone(1.25);
  static readonly int[] Sat={256,384,448,320};
  static readonly int[] Contrast={256,288,320,384};
  static int Correct(int v,int luma,int profile){int saturated=luma+((v-luma)*Sat[profile])/256;return Clamp(128+((saturated-128)*Contrast[profile])/256,0,255);}
  static readonly byte[] IdentityTone=BuildTone(1.0);
  static byte[] BuildTone(double gamma){var a=new byte[256];for(int i=0;i<256;i++)a[i]=(byte)Math.Round(255*Math.Pow(i/255.0,gamma));return a;}
  static void Put32(byte[] b,int p,uint v) {for(int i=0;i<4;i++) b[p+i]=(byte)(v>>(i*8));}
  static uint Get32(byte[] b,int p) {return (uint)b[p]|((uint)b[p+1]<<8)|((uint)b[p+2]<<16)|((uint)b[p+3]<<24);}
  static void ReadExact(Stream s,byte[] b){int p=0;while(p<b.Length){int n=s.Read(b,p,b.Length-p);if(n==0)throw new Exception("ESP disconnected");p+=n;}}
  public static void RunBridge(string port,uint key,int monitor,int fps,bool stretch) {
    IntPtr input=GetStdHandle(-10);uint original;bool restore=GetConsoleMode(input,out original);
    if(restore)SetConsoleMode(input,(original|0x80u)&~0x40u);
    bool timer=timeBeginPeriod(1)==0;
    try{RunBridgeInner(port,key,monitor,fps,stretch);}finally{if(timer)timeEndPeriod(1);if(restore)SetConsoleMode(input,original);}
  }
  static void RunBridgeInner(string port,uint key,int monitor,int fps,bool stretch) {
    CaptureFps=fps;Tone=BuildTone(Gamma);
    for(;;){
      try{RunSession(port,key,monitor,stretch);return;}
      catch(IOException e){Console.WriteLine("Link interrupted: "+e.Message);}
      catch(TimeoutException e){Console.WriteLine("Link timed out: "+e.Message);}
      catch(UnauthorizedAccessException e){Console.WriteLine("USB port unavailable: "+e.Message);}
      Console.WriteLine("Reconnecting in 3 seconds; Q exits.");
      for(int i=0;i<30;i++){if(Console.KeyAvailable&&Console.ReadKey(true).Key==ConsoleKey.Q)return;Thread.Sleep(100);}
    }
  }
  static void RunSession(string port,uint key,int monitor,bool stretch) {
    using(var usb=new SerialPort(port,115200,Parity.None,8,StopBits.One)) {
      usb.DtrEnable=false;usb.RtsEnable=false;usb.Handshake=Handshake.None;
      usb.ReadTimeout=250;usb.WriteTimeout=3500;usb.ReadBufferSize=65536;usb.WriteBufferSize=65536;
      try{usb.Open();}catch(IOException e){throw UsbFailure("opening COM port",e);}
      try {
      // Explicit DTR-low interval lets firmware discard the previous session.
      Thread.Sleep(500);usb.DiscardInBuffer();usb.DiscardOutBuffer();
      usb.RtsEnable=true;usb.DtrEnable=true;Thread.Sleep(800);
      usb.DiscardInBuffer();usb.DiscardOutBuffer();
      if(!dirty)LoadSettings(usb);
      Console.WriteLine("Waiting for S3 {1} link on {0}...",port,HandheldOnly?"3DS-only":Handheld?"CRT + 3DS":"CRT PWM64");
      byte[] request=System.Text.Encoding.ASCII.GetBytes(HandheldOnly?"BR45ONLY":Handheld?"BR45BOTH":"BR43OPEN");WriteUSB(usb,request,"OPEN handshake");
      byte[] hello=new byte[8];int pos=0;var wait=Stopwatch.StartNew();
      while(pos<hello.Length&&wait.ElapsedMilliseconds<65000){
        if(Console.KeyAvailable&&Console.ReadKey(true).Key==ConsoleKey.Q)return;
        try{int n=usb.Read(hello,pos,hello.Length-pos);if(n>0)pos+=n;}catch(TimeoutException){}catch(IOException e){throw UsbFailure("CRT handshake read",e);}
      }
      if(pos==8){
        string code=System.Text.Encoding.ASCII.GetString(hello);
        switch(code){
          case "NOMEM3DS": throw new IOException("S3 could not allocate 3DS video buffers; restart and check heap.");
          case "NOMEMUSB": throw new IOException("S3 USB receive buffer allocation failed; inspect Serial0 boot log.");
          case "NOAP!!!!": throw new IOException("S3 access point failed to start.");
          case "NOSTA!!!": throw new IOException("CRT has not joined the S3 Wi-Fi access point.");
          case "NOTCP!!!": throw new IOException("CRT joined Wi-Fi but TCP port 4777 is not responding.");
          case "NOHELLO!": throw new IOException("CRT TCP connected but did not send a handshake.");
          case "BADHELLO": throw new IOException("CRT firmware/protocol mismatch; flash R44 receiver.");
          case "VIDFAIL!": throw new IOException("CRT DMA viewport allocation failed; inspect CRT serial log.");
          case "IVADWAIT": throw new IOException("CRT Wi-Fi works; IVAD initialization is not ready.");
        }
      }
      if(HandheldOnly){if(pos!=8||System.Text.Encoding.ASCII.GetString(hello)!="DS45OK!!")throw new IOException("3DS USB handshake failed; check S3 firmware");ModeCount=6;}else{
      if(pos!=8||hello[0]!='B'||hello[1]!='C'||hello[2]!='4'||(hello[3]!='4'&&hello[3]!='2'&&hello[3]!='1')||hello[4]!=0||hello[5]!=1||!((hello[6]==192&&hello[7]==0)||(hello[6]==128&&hello[7]==1)))throw new IOException("PWM64 handshake failed; verify R52 S3 and R41/R42/R44 receiver and CRT radio log.");
      ModeCount=hello[7]==1?6:4;
      if(Mode>=ModeCount){Mode=0;Console.WriteLine("CRT is in RAM fallback: 256x192 maximum until high raster is available.");}
      Console.WriteLine("CRT raster: 256x{0}; keys 1-{1} available; CRT R4{2}",hello[7]==1?384:192,ModeCount,(char)hello[3]);
      }
      if(Handheld||HandheldOnly)Console.WriteLine("3DS: {3}x{4} JPEG -> 400x240 LCD, target {0} FPS, adaptive quality up to {1}, budget {2} kbps, S3 port 4778",HandheldFps,HandheldQuality,HandheldBudgetKbps,HandheldWidth,HandheldWidth*3/5);
      if(!HandheldOnly)Console.WriteLine("Native USB -> S3 -> Wi-Fi -> CRT: PWM64, target {0} FPS, frame window {1}, R52 PSRAM queued forwarding + lossless block delta",CaptureFps,Window);
      if(HandheldHid&&(Handheld||HandheldOnly)){WriteUSB(usb,System.Text.Encoding.ASCII.GetBytes("BI55"),"Enable 3DS HID for this session");Console.WriteLine("3DS USB gamepad/keyboard enabled for current session");}
      RunPipeline(usb,key,monitor,stretch);
      } finally { try {usb.DtrEnable=false;usb.RtsEnable=false;Thread.Sleep(300);} catch(IOException){} catch(InvalidOperationException){} }
    }
  }
  public static void RunUsbTest(string port){
    using(var usb=new SerialPort(port,115200,Parity.None,8,StopBits.One)){
      usb.DtrEnable=true;usb.RtsEnable=true;usb.Handshake=Handshake.None;
      usb.ReadTimeout=250;usb.WriteTimeout=12000;usb.ReadBufferSize=65536;usb.WriteBufferSize=65536;
      usb.Open();Thread.Sleep(800);usb.DiscardInBuffer();usb.DiscardOutBuffer();
      WriteUSB(usb,System.Text.Encoding.ASCII.GetBytes("BR43TEST"),"USB test handshake");
      string hello=System.Text.Encoding.ASCII.GetString(ReadControl(usb,8,5000));
      if(hello!="USB43OK!")throw new IOException("USB test unavailable: "+hello);
      byte[] block=new byte[32768];var timer=Stopwatch.StartNew();double totalWrite=0;
      for(int i=0;i<16;i++){
        for(int j=0;j<block.Length;j++)block[j]=(byte)(((j+i*17)*29+7)&255);
        var t=Stopwatch.StartNew();WriteUSB(usb,block,"USB test block "+(i+1));totalWrite+=t.Elapsed.TotalMilliseconds;
        byte[] reply=ReadControl(usb,5,6000);
        if(reply[0]!='B'||Get32(reply,1)!=(uint)(i+1))throw new IOException("USB test failed: "+System.Text.Encoding.ASCII.GetString(reply));
      }
      Console.WriteLine("USB ONLY: 524288 bytes verified | {0:F2} Mbit/s including block ACKs | write time {1:F1} ms total",524288*8.0/timer.ElapsedMilliseconds/1000.0,totalWrite);
    }
  }
  static readonly uint[] CrcTable=BuildCRC();
  static uint[] BuildCRC(){var t=new uint[256];for(uint i=0;i<256;i++){uint c=i;for(int j=0;j<8;j++)c=(c>>1)^((c&1)!=0?0xEDB88320u:0u);t[i]=c;}return t;}
  static uint CRC32(byte[] data,int start,int length){uint c=0xFFFFFFFFu;for(int i=start;i<start+length;i++)c=(c>>8)^CrcTable[(c^data[i])&255];return ~c;}
  // Settings use the same native CDC port but never enter the CRT TCP stream.
  static byte[] ReadControl(SerialPort usb,int length,int timeout){
    byte[] b=new byte[length];int pos=0;var sw=Stopwatch.StartNew();
    while(pos<length&&sw.ElapsedMilliseconds<timeout){try{int n=usb.Read(b,pos,length-pos);if(n>0)pos+=n;}catch(TimeoutException){}catch(IOException e){throw UsbFailure("settings response read",e);}}
    if(pos!=length)throw new IOException("S3 control response timed out ("+pos+"/"+length+" bytes); USB may be reconnecting; verify R52 S3 firmware if persistent");return b;
  }
  static bool ValidFlags(int c){return (c>=0&&(c<=1||(c>=8&&c<=15)))||(c>=256&&(c&256)!=0&&(c&~0x7ff3f)==0&&((c>>1)&7)<Widths.Length&&((c>>9)&3)<=2&&((c>>11)&15)<=8&&((c>>15)&15)<=8);}
  static void PrintSettings(string state){var v=View;Console.WriteLine("Zoom {0}% | X {1:+0;-0;0} Y {2:+0;-0;0} | gamma {3:F2} | cursor {4} | {5} FPS cap | {6}x{7} | colour {9} | {8}",v.Zoom,v.X,v.Y,Gamma,ShowCursor,CaptureFps,Widths[Mode],Heights[Mode],state,Profiles[Profile]);var q=Quant;Console.WriteLine("Quantization: {0} colours | endpoint bias {1} | deadband +/-{2} RGB levels",q.Mode==0?64:q.Mode==1?27:8,q.Bias,q.Dead);}
  static void LoadSettings(SerialPort usb){
    byte[] req=System.Text.Encoding.ASCII.GetBytes("BR43GET!");WriteUSB(usb,req,"settings GET");
    byte[] b=ReadControl(usb,32,3000);string magic=System.Text.Encoding.ASCII.GetString(b,0,4);
    if((magic!="BS32"&&magic!="BN32")||CRC32(b,0,28)!=Get32(b,28))throw new IOException("Invalid S3 settings response");
    if(magic=="BS32"){
      int z=(int)Get32(b,4),x=unchecked((int)Get32(b,8)),y=unchecked((int)Get32(b,12)),g=(int)Get32(b,16),f=(int)Get32(b,20),c=(int)Get32(b,24);
      if(z<25||z>400||x< -256||x>256||y< -192||y>192||g<50||g>250||f<1||f>120||!ValidFlags(c))throw new IOException("Invalid saved S3 settings");
      View=new Geometry(z,x,y);Gamma=g/100.0;Tone=BuildTone(Gamma);if(!UseLaunchCaptureSettings){CaptureFps=(c&264)==0?Math.Max(f,CaptureFps):f;ShowCursor=(c&1)!=0;}if((c&256)!=0){Mode=(c>>1)&7;Profile=(c>>4)&3;}else{Mode=4;Profile=1;}
      if((c&256)!=0){Quant=(c&0x7fe00)==0?new Quantizer(0,0,0):new Quantizer((c>>9)&3,((c>>11)&15)*5,((c>>15)&15)*5);}else{dirty=true;changedAt=NowMs();}
    }
    PrintSettings(magic=="BS32"?"restored from S3 flash":"no saved S3 settings; using launch defaults");
  }
  static bool SaveSettings(SerialPort usb){
    byte[] b=new byte[32];b[0]=66;b[1]=67;b[2]=51;b[3]=50;var v=View;
    Put32(b,4,(uint)v.Zoom);Put32(b,8,unchecked((uint)v.X));Put32(b,12,unchecked((uint)v.Y));Put32(b,16,(uint)Math.Round(Gamma*100));Put32(b,20,(uint)CaptureFps);Put32(b,24,(uint)(256|(Profile<<4)|(Mode<<1)|(ShowCursor?1:0)|QuantFlags(Quant)));Put32(b,28,CRC32(b,0,28));
    WriteUSB(usb,b,"settings save");
    byte[] message=ReadMessage(usb,9000);if(message[0]!='S')throw new IOException("Expected S3 settings reply");
    string reply=System.Text.Encoding.ASCII.GetString(message,1,4);
    if(reply=="OK32"){PrintSettings("saved to S3 flash");return true;}if(reply=="ER32"){PrintSettings("NOT SAVED: S3 flash write failed; P to retry");return false;}throw new IOException("Invalid S3 settings ACK");
  }
  // Independent lossless block compression; no temporal reference or accumulated frame errors.
  // Literal token 0..127 = 1..128 bytes. Match token 128..255 = 3..130 bytes,
  // followed by little-endian backward distance (1..4096).
  static int Hash(byte[] b,int p){return ((b[p]*251+b[p+1])*251+b[p+2])&4095;}
  static readonly int[] CompressionHistory=new int[4096];
  static readonly byte[] DeltaScratch=new byte[1536];
  static byte[] Compress(byte[] b,int start,int size){
    int[] last=CompressionHistory; for(int k=0;k<last.Length;k++)last[k]=-1;
    using(var o=new MemoryStream(size)){
      int p=0,literal=0;
      while(p<size){
        int len=0,dist=0;
        if(p+2<size){int hash=Hash(b,start+p);int q=last[hash];last[hash]=p;
          if(q>=0&&p-q<=4096){int cap=Math.Min(130,size-p);while(len<cap&&b[start+q+len]==b[start+p+len])len++;if(len>=4)dist=p-q;}}
        if(dist!=0){
          while(literal<p){int n=Math.Min(128,p-literal);o.WriteByte((byte)(n-1));o.Write(b,start+literal,n);literal+=n;}
          o.WriteByte((byte)(128+len-3));o.WriteByte((byte)dist);o.WriteByte((byte)(dist>>8));
          for(int j=1;j<len&&p+j+2<size;j++)last[Hash(b,start+p+j)]=p+j;
          p+=len;literal=p;
        }else{p++;if(p-literal==128){o.WriteByte(127);o.Write(b,start+literal,128);literal=p;}}
      }
      while(literal<p){int n=Math.Min(128,p-literal);o.WriteByte((byte)(n-1));o.Write(b,start+literal,n);literal+=n;}
      return o.ToArray();
    }
  }
  // First frame/session or mode change is independent; subsequent frames use lossless block deltas.
  static byte[] BuildWire(byte[] packet,uint key,uint seq,byte[] previous){
    int N=packet.Length-16;int block=Widths[ModeForSize(N)]*6/8*8;
    using(var wire=new MemoryStream(N+128)){
      packet[0]=66;packet[1]=67;packet[2]=50;packet[3]=57;
      Put32(packet,4,key);Put32(packet,8,seq);Put32(packet,12,(uint)N);
      wire.Write(packet,0,16);
      for(int p=16;p<16+N;p+=block){
        byte[] diff=null;
        if(previous!=null&&previous.Length==packet.Length){
          bool same=true;for(int i=0;i<block;i++)if(packet[p+i]!=previous[p+i]){same=false;break;}
          if(same){wire.WriteByte(0);wire.WriteByte(0x40);continue;}
          diff=DeltaScratch;for(int i=0;i<block;i++)diff[i]=(byte)(packet[p+i]^previous[p+i]);
        }
        byte[] packed=Compress(packet,p,block);
        bool use=packed.Length<block;int tag=use?(packed.Length|0x8000):block;
        if(diff!=null){
          byte[] delta=Compress(diff,0,block);
          if(delta.Length<(use?packed.Length:block)){packed=delta;use=true;tag=0xc000|delta.Length;}
        }
        wire.WriteByte((byte)tag);wire.WriteByte((byte)(tag>>8));
        if(use)wire.Write(packed,0,packed.Length);else wire.Write(packet,p,block);
      }
      byte[] crc=new byte[4];Put32(crc,0,CRC32(packet,16,N));wire.Write(crc,0,4);
      return wire.ToArray();
    }
  }
  sealed class Pending { public uint Seq;public int Bytes; public long SentAt=NowMs(); public Pending(uint seq,int bytes){Seq=seq;Bytes=bytes;} }
  sealed class Latest {
    public readonly object Gate=new object();public readonly AutoResetEvent Ready=new AutoResetEvent(false);
    public volatile bool Stop;public byte[] Frame;public Exception Error;public int Dropped;
    public double CaptureMs;
  }
  // Continuous USB stream; only complete-frame CRT acknowledgments.
  static IOException UsbFailure(string stage,Exception e){
    return new IOException("Windows USB failure during "+stage+" (0x"+e.HResult.ToString("X8")+"): "+e.Message,e);
  }
  static void WriteUSB(SerialPort usb,byte[] data,string stage){
    try{usb.Write(data,0,data.Length);}
    catch(IOException e){throw UsbFailure(stage,e);}
    catch(TimeoutException e){throw UsbFailure(stage,e);}
    // Never retry a possibly partial write inside the same byte stream.
  }
  static byte[] ReadRecord(SerialPort usb,int timeout){
    byte[] message=new byte[5];int pos=0;var sw=Stopwatch.StartNew();
    while(pos<5&&sw.ElapsedMilliseconds<timeout){try{int n=usb.Read(message,pos,5-pos);if(n>0)pos+=n;}catch(TimeoutException){}catch(IOException e){throw UsbFailure("display ACK read",e);}}
    if(pos!=5)throw new TimeoutException("S3 response missing or incomplete ("+pos+"/5 bytes)");
    if(message[0]=='E'){
      string code=System.Text.Encoding.ASCII.GetString(message,1,4);string reason;
      switch(code){case "PART":reason="Incomplete 3DS USB envelope timed out";break;case "FIN!":reason="CRT closed TCP (FIN)";break;case "RST!":reason="TCP connection reset";break;case "WIFI":reason="CRT Wi-Fi association absent";break;case "TCPR":reason="socket receive failure (S3 UART has errno)";break;case "CHDR":reason="CRT invalid frame header/key";break;case "CMOD":reason="CRT unsupported frame size";break;case "CSEQ":reason="CRT frame sequence mismatch";break;case "CREF":reason="CRT missing delta reference";break;case "CTAG":reason="CRT invalid block tag";break;case "CLZ!":reason="CRT block decompression failed";break;case "CCRC":reason="CRT frame CRC mismatch";break;case "CACK":reason="CRT could not send display ACK";break;default:reason="transport failure";break;}
      throw new IOException("S3 reported "+code+": "+reason);
    }
    return message;
  }
  [StructLayout(LayoutKind.Sequential)] struct MouseInput { public int dx,dy;public uint data,flags,time;public UIntPtr extra; }
  [StructLayout(LayoutKind.Sequential)] struct NativeInput { public uint type;public MouseInput mouse; }
  [DllImport("user32.dll",SetLastError=true)] static extern uint SendInput(uint count,NativeInput[] inputs,int size);
  static int mouseButtons=0;static long mouseAt=0;static int mouseRemainderX,mouseRemainderY;
  [DllImport("user32.dll",SetLastError=true)] static extern bool SetCursorPos(int x,int y);
  static void ApplyMouse(int dx,int dy,int buttons){
    uint flags=(dx!=0||dy!=0)?1u:0u;int delta=buttons^mouseButtons;
    if((delta&1)!=0)flags|=(buttons&1)!=0?2u:4u;
    if((delta&2)!=0)flags|=(buttons&2)!=0?8u:16u;
    if(flags==0)return;
    NativeInput input=new NativeInput();input.mouse.dx=dx;input.mouse.dy=dy;input.mouse.flags=flags;
    if(SendInput(1,new NativeInput[]{input},Marshal.SizeOf(typeof(NativeInput)))==1)mouseButtons=buttons;
  }
  static void ReleaseMouse(){if(mouseButtons!=0)ApplyMouse(0,0,0);}
  static int ScaleMouse(int movement,int percent,ref int remainder){
    int scaled=movement*Clamp(percent,10,400)+remainder;int delta=scaled/100;remainder=scaled-delta*100;return delta;
  }
  static bool MapDrawing(int x,int y,Rectangle source,Rectangle target,int w,int h,out Point point){
    point=Point.Empty;
    if(x<0||x>=320||y<0||y>=192||source.Width<=0||source.Height<=0||target.Width<=0||target.Height<=0||w<=0||h<=0)return false;
    // Pixel centres; invert the exact host capture transform, including letterboxing.
    double px=(x+0.5)*w/320.0,py=(y+0.5)*h/192.0;
    if(px<target.Left||px>=target.Right||py<target.Top||py>=target.Bottom)return false;
    point=new Point(source.Left+Clamp((int)((px-target.Left)*source.Width/target.Width),0,source.Width-1),source.Top+Clamp((int)((py-target.Top)*source.Height/target.Height),0,source.Height-1));return true;
  }
  static void MouseRecord(uint value){
    int flags=(int)((value>>16)&255);
    if(flags==0x40){
      int token=(int)(value&255);
      if(dsConnected&&AllowDualHotkey&&token!=0&&((value>>8)&255)==0&&(token!=lastDualToken||NowMs()-lastDualAt>2000)){lastDualToken=token;lastDualAt=NowMs();Interlocked.Increment(ref DualToggleCounter);}
      return;
    }
    if(!AllowHandheldMouse||!dsConnected){ReleaseMouse();return;}
    if((flags&0xfc)==0x80){
      if(!AllowDrawing||(flags&1)==0){ReleaseMouse();return;}
      int x=(int)(value&255)|((flags&2)<<7),y=(int)((value>>8)&255);Point point;
      lock(drawingGate){if(!MapDrawing(x,y,drawingSource,drawingTarget,drawingW,drawingH,out point)){ReleaseMouse();return;}}
      // Limit pen injection to the actual selected source, including non-primary desktop coordinates.
      Screen sourceScreen=null;foreach(Screen screen in Screen.AllScreens)if(screen.Bounds.Contains(point)&&(!String.IsNullOrEmpty(NativeMonitorName)?screen.DeviceName==NativeMonitorName:true)){sourceScreen=screen;break;}
      if(sourceScreen==null||!SetCursorPos(point.X,point.Y)){ReleaseMouse();return;}
      mouseAt=NowMs();ApplyMouse(0,0,1);return;
    }
    if(flags>3){ReleaseMouse();return;}
    mouseAt=NowMs();ApplyMouse(ScaleMouse(unchecked((sbyte)value),TrackpadX,ref mouseRemainderX),ScaleMouse(unchecked((sbyte)(value>>8)),TrackpadY,ref mouseRemainderY),flags);
  }
  static int GainSample(int sample,int gain){
    gain=Clamp(gain,0,400);if(gain==100)return sample;
    int value=Math.Abs(sample)*gain/100;const int knee=24576,headroom=8191;
    if(gain>100&&value>knee){int excess=value-knee;value=knee+(int)((long)headroom*excess/(headroom+excess));}
    return sample<0?-value:value;
  }
  static void ApplyMaster(byte[] pcm){
    int gain=MasterVolume;if(gain==100)return;
    for(int i=0;i+1<pcm.Length;i+=2){int sample=(short)(pcm[i]|(pcm[i+1]<<8));int output=GainSample(sample,gain);pcm[i]=(byte)output;pcm[i+1]=(byte)(output>>8);}
  }
  public static void InputAudioSelfTest(){
    Point p;Rectangle source=new Rectangle(-800,200,800,480),target=new Rectangle(0,0,400,240);
    if(!MapDrawing(0,0,source,target,400,240,out p)||p.X!=-799||p.Y!=201)throw new Exception("Drawing first pixel mapping");
    if(!MapDrawing(319,191,source,target,400,240,out p)||p.X!=-2||p.Y!=678)throw new Exception("Drawing last pixel mapping");
    if(MapDrawing(0,0,source,new Rectangle(40,0,320,240),400,240,out p)||MapDrawing(320,0,source,target,400,240,out p))throw new Exception("Drawing letterbox bounds");
    int rem=0,total=0;for(int i=0;i<10;i++)total+=ScaleMouse(1,35,ref rem);if(total!=3||rem!=50)throw new Exception("Fractional trackpad");
    for(int gain=0;gain<=400;gain+=25){int previous=-32768;for(int sample=-32768;sample<=32767;sample++){int v=GainSample(sample,gain);if(v<previous||v<-32768||v>32767||(gain==100&&v!=sample)||(gain==0&&v!=0))throw new Exception("Master gain bounds");previous=v;}}
    Console.WriteLine("PASS drawing geometry, fractional sensitivity, master volume range");
  }
  static bool Diagnostic(byte[] message){uint value=Get32(message,1);
    switch(message[0]){
      case (byte)'O': dsAudioOnline=value!=0;Console.WriteLine("3DS audio TCP {0}",dsAudioOnline?"CONNECTED":"DISCONNECTED");return true;
      case (byte)'M': MouseRecord(value);return true;
      case (byte)'n': netFlags=value;return true;
      case (byte)'l': netLeases=value;return true;
      case (byte)'i': netIP=value;return true;
      case (byte)'q': netDNS=value;return true;
      case (byte)'h': netHTTP=value;return true;
      case (byte)'K': dsCredit=value;creditKnown=true;return true;
      case (byte)'X': psramKiB=value;return true;
      case (byte)'a': psramFlags=value;return true;
      case (byte)'t': clientTiming=value;return true;
      case (byte)'j': sendTiming=value;return true;
      case (byte)'P': if(!memKnown&&value==0)Console.WriteLine("WARNING: PSRAM not registered in heap; see PSRAM init flags below. Internal RAM video buffers remain supported.");memKnown=true;psramTotalKiB=value;return true;
      case (byte)'Y': crtQueued=value;return true;
      case (byte)'Z': crtQueuePeak=value;return true;
      case (byte)'r': s3Reset=value;return true;
      case (byte)'D': if(dsConnected!=(value!=0)){lastDualToken=-1;lastDualAt=0;}if(dsConnected!=(value!=0))Console.WriteLine("3DS TCP {0}",value!=0?"CONNECTED":"DISCONNECTED");dsConnected=value!=0;if(!dsConnected)ReleaseMouse();return true;
      case (byte)'d': dsDiag=true;dsDiagAt=NowMs();uint st=value&255,sta=(value>>8)&255,fail=(value>>16)&255;if(st!=dsStage||sta!=dsStations||fail!=dsFailure)Console.WriteLine("3DS stage: {0} | AP stations {1} | last failure {2}",DsName(DsStages,st),sta,DsName(DsFailures,fail));dsStage=st;dsStations=sta;dsFailure=fail;return true;
      case (byte)'e': dsErr=unchecked((int)value);return true;
      case (byte)'p': dsPeer=value;return true;
      case (byte)'f': dsRequests=value;return true;
      case (byte)'u': dsReceived=value;return true;
      case (byte)'m': dsPublished=value;return true;
      case (byte)'v': dsDelivered=value;return true;
      case (byte)'g': dsDecoded=value;return true;
      case (byte)'b': dsBad=value;return true;
      case (byte)'c': dsLastSeq=value;return true;
      case (byte)'J': if(dsPending==0||value!=dsPending)throw new IOException("Unexpected 3DS upload ACK");dsPending=0;dsBytes=0;dsUploaded++;return true;
      case (byte)'R': crtParse=(value&65535)/10.0;crtRender=(value>>16)/10.0;return true;
      case (byte)'I': crtHeap=(int)(value&65535);crtRssi=unchecked((sbyte)(value>>16));return true;
      case (byte)'W': tcpBusy=(int)value;return true;
      case (byte)'Q': queuePeak=(int)value;return true;
      case (byte)'H': s3Heap=(int)(value&65535);s3MinHeap=(int)(value>>16);return true;
      default:return false;
    }
  }
  static byte[] ReadMessage(SerialPort usb,int timeout){var sw=Stopwatch.StartNew();
    while(sw.ElapsedMilliseconds<timeout){byte[] m=ReadRecord(usb,Math.Max(1,timeout-(int)sw.ElapsedMilliseconds));if(!Diagnostic(m))return m;}
    throw new TimeoutException("Expected ACK or settings response; received diagnostics only");
  }
  static void AcceptAck(byte[] ack,Queue<Pending> pending,ref int displayed,ref long bytes){
    if(ack[0]!='A'||pending.Count==0||Get32(ack,1)!=pending.Peek().Seq)throw new IOException("Invalid CRT display ACK; reconnecting");
    Pending item=pending.Dequeue();bytes+=item.Bytes;displayed++;
  }
  static void ReadAck(SerialPort usb,Queue<Pending> pending,ref int displayed,ref long bytes){
    byte[] ack;
    try{ack=ReadMessage(usb,9000);}catch(TimeoutException e){throw new IOException("CRT display ACK timed out after USB write completed",e);}
    AcceptAck(ack,pending,ref displayed,ref bytes);
  }
  static void SendFrame(SerialPort usb,byte[] wire,uint id,Queue<Pending> pending,ref int displayed,ref long bytes){
    pending.Enqueue(new Pending(id,wire.Length));
    var timer=Stopwatch.StartNew();WriteUSB(usb,wire,"complete frame "+id);usbWriteMs+=timer.Elapsed.TotalMilliseconds;sentFrames++;
  }
  static bool Controls(out bool changed,out bool forceSave){
    changed=false;forceSave=false;bool running=true;
    while(Console.KeyAvailable){var input=Console.ReadKey(true);var key=input.Key;var v=View;var oldQ=Quant;int oldMode=Mode,oldFps=CaptureFps,oldProfile=Profile;double oldGamma=Gamma;bool oldCursor=ShowCursor;int step=(input.Modifiers&ConsoleModifiers.Shift)!=0?1:4;
      if(key==ConsoleKey.Q){running=false;break;}
      if(key==ConsoleKey.G){Gamma=Gamma>=1.99?0.75:Math.Round(Gamma+0.25,2);Tone=BuildTone(Gamma);}
      else if(key==ConsoleKey.B){Profile=(Profile+1)%Profiles.Length;Tone=BuildTone(Gamma);}
      else if(key==ConsoleKey.C)ShowCursor=!ShowCursor;
      else if(key==ConsoleKey.N){var q=Quant;Quant=new Quantizer((q.Mode+1)%3,q.Bias,q.Dead);}
      else if(key==ConsoleKey.U||key==ConsoleKey.J){var q=Quant;Quant=new Quantizer(q.Mode,Clamp(q.Bias+(key==ConsoleKey.U?5:-5),0,40),q.Dead);}
      else if(key==ConsoleKey.K||key==ConsoleKey.L){var q=Quant;Quant=new Quantizer(q.Mode,q.Bias,Clamp(q.Dead+(key==ConsoleKey.K?5:-5),0,40));}
      else if(key==ConsoleKey.M)Quant=new Quantizer(0,0,0);
      else if(key==ConsoleKey.OemPlus||key==ConsoleKey.Add||key==ConsoleKey.E||input.KeyChar=='+'||input.KeyChar=='=')CaptureFps=Math.Min(120,CaptureFps+5);
      else if(key==ConsoleKey.OemMinus||key==ConsoleKey.Subtract||key==ConsoleKey.V||input.KeyChar=='-')CaptureFps=Math.Max(1,CaptureFps-5);
      else if(key==ConsoleKey.T)CaptureFps=120;
      else if(key==ConsoleKey.F)Mode=(Mode+1)%ModeCount;
      else if((int)key>=(int)ConsoleKey.D1&&(int)key<(int)ConsoleKey.D1+ModeCount)Mode=(int)key-(int)ConsoleKey.D1;
      else if((int)key>=(int)ConsoleKey.NumPad1&&(int)key<(int)ConsoleKey.NumPad1+ModeCount)Mode=(int)key-(int)ConsoleKey.NumPad1;
      else if(key==ConsoleKey.PageUp||key==ConsoleKey.Z)View=new Geometry(Clamp(v.Zoom+5,25,400),v.X,v.Y);
      else if(key==ConsoleKey.PageDown||key==ConsoleKey.X)View=new Geometry(Clamp(v.Zoom-5,25,400),v.X,v.Y);
      else if(key==ConsoleKey.LeftArrow||key==ConsoleKey.A)View=new Geometry(v.Zoom,Clamp(v.X-step,-256,256),v.Y);
      else if(key==ConsoleKey.RightArrow||key==ConsoleKey.D)View=new Geometry(v.Zoom,Clamp(v.X+step,-256,256),v.Y);
      else if(key==ConsoleKey.UpArrow||key==ConsoleKey.W)View=new Geometry(v.Zoom,v.X,Clamp(v.Y-step,-192,192));
      else if(key==ConsoleKey.DownArrow||key==ConsoleKey.S)View=new Geometry(v.Zoom,v.X,Clamp(v.Y+step,-192,192));
      else if(key==ConsoleKey.R)View=new Geometry(100,0,0);
      else if(key==ConsoleKey.P){forceSave=true;continue;}
      else if(key==ConsoleKey.H){Help();PrintSettings("current");continue;}
      else continue;
      // Holding an arrow at the limit must not invalidate the latest frame,
      // reset quantizer history, or keep postponing the flash write.
      var n=View;var qn=Quant;
      bool geom=n.Zoom!=v.Zoom||n.X!=v.X||n.Y!=v.Y;
      bool quantChanged=qn.Mode!=oldQ.Mode||qn.Bias!=oldQ.Bias||qn.Dead!=oldQ.Dead;
      if(!geom)View=v;if(!quantChanged)Quant=oldQ;
      changed|=geom||quantChanged||Mode!=oldMode||CaptureFps!=oldFps||Profile!=oldProfile||Gamma!=oldGamma||ShowCursor!=oldCursor;
    }
    return running;
  }

  // Shared-mode WASAPI loopback: 24 kHz stereo PCM16, 20 ms packets.
  sealed class Wasapi54 {
    [ComImport,Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] class Enumerator {}
    [ComImport,Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)] interface IEnum {
      [PreserveSig] int EnumAudioEndpoints(int flow,uint mask,out IntPtr devices);
      [PreserveSig] int GetDefaultAudioEndpoint(int flow,int role,out IDevice device);
    }
    [ComImport,Guid("D666063F-1587-4E43-81F1-B948E807363F"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)] interface IDevice {
      [PreserveSig] int Activate(ref Guid id,uint context,IntPtr activation,[MarshalAs(UnmanagedType.IUnknown)] out object service);
    }
    [ComImport,Guid("1CB9AD4C-DBFA-4c32-B178-C2F568A703B2"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)] interface IClient {
      [PreserveSig] int Initialize(int mode,uint flags,long duration,long periodicity,IntPtr format,IntPtr session);
      [PreserveSig] int GetBufferSize(out uint size);
      [PreserveSig] int GetStreamLatency(out long latency);
      [PreserveSig] int GetCurrentPadding(out uint padding);
      [PreserveSig] int IsFormatSupported(int mode,IntPtr format,out IntPtr closest);
      [PreserveSig] int GetMixFormat(out IntPtr format);
      [PreserveSig] int GetDevicePeriod(out long defaultPeriod,out long minimum);
      [PreserveSig] int Start();
      [PreserveSig] int Stop();
      [PreserveSig] int Reset();
      [PreserveSig] int SetEventHandle(IntPtr handle);
      [PreserveSig] int GetService(ref Guid id,[MarshalAs(UnmanagedType.IUnknown)] out object service);
    }
    [ComImport,Guid("C8ADBD64-E71E-48a0-A4DE-185C395CD317"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)] interface ICapture {
      [PreserveSig] int GetBuffer(out IntPtr data,out uint frames,out uint flags,out ulong pos,out ulong qpc);
      [PreserveSig] int ReleaseBuffer(uint frames);
      [PreserveSig] int GetNextPacketSize(out uint frames);
    }
    [StructLayout(LayoutKind.Sequential,Pack=2)] struct Wave {
      public ushort tag,channels;public uint samples,bytes;public ushort align,bits,extra;
    }
    public volatile bool Stop;
    public volatile Exception Error;
    public bool Reported;
    public long CapturedPackets,DroppedPackets,SentPackets;
    readonly object gate=new object();
    readonly Queue<byte[]> packets=new Queue<byte[]>();
    byte[] packet=new byte[1920];int used=0;
    public byte[] Take(){byte[] result;lock(gate){if(!dsAudioOnline){packets.Clear();return null;}result=packets.Count>0?packets.Dequeue():null;}if(result!=null)ApplyMaster(result);return result;}
    void Feed(byte[] b){if(!dsAudioOnline){used=0;lock(gate)packets.Clear();return;}int pos=0;while(pos<b.Length){int n=Math.Min(packet.Length-used,b.Length-pos);Buffer.BlockCopy(b,pos,packet,used,n);pos+=n;used+=n;if(used==packet.Length){lock(gate){while(packets.Count>=6){packets.Dequeue();Interlocked.Increment(ref DroppedPackets);}packets.Enqueue(packet);Interlocked.Increment(ref CapturedPackets);}packet=new byte[1920];used=0;}}}
    static void Check(int hr){if(hr<0)Marshal.ThrowExceptionForHR(hr);}
    static void Release(object o){if(o!=null&&Marshal.IsComObject(o))Marshal.ReleaseComObject(o);}
    public void Run(){
      IEnum enumerator=null;IDevice device=null;IClient client=null;ICapture capture=null;IntPtr format=IntPtr.Zero;bool playing=false;
      try{
        enumerator=(IEnum)new Enumerator();Check(enumerator.GetDefaultAudioEndpoint(0,1,out device));
        Guid iid=typeof(IClient).GUID;object raw;Check(device.Activate(ref iid,23,IntPtr.Zero,out raw));client=(IClient)raw;
        Wave wave=new Wave();wave.tag=1;wave.channels=2;wave.samples=24000;wave.bytes=96000;wave.align=4;wave.bits=16;
        format=Marshal.AllocHGlobal(Marshal.SizeOf(typeof(Wave)));Marshal.StructureToPtr(wave,format,false);
        Check(client.Initialize(0,0x88020000u,400000,0,format,IntPtr.Zero));
        iid=typeof(ICapture).GUID;Check(client.GetService(ref iid,out raw));capture=(ICapture)raw;Check(client.Start());playing=true;
        Console.WriteLine("Audio loopback active: 24 kHz stereo PCM16");
        while(!Stop){
          uint n;Check(capture.GetNextPacketSize(out n));
          while(n>0&&!Stop){
            IntPtr data;uint frames,flags;ulong pos,qpc;Check(capture.GetBuffer(out data,out frames,out flags,out pos,out qpc));
            try{if(frames>0&&frames<=240000){byte[] b=new byte[checked((int)frames*4)];if((flags&2)==0)Marshal.Copy(data,b,0,b.Length);Feed(b);}}finally{Check(capture.ReleaseBuffer(frames));}
            Check(capture.GetNextPacketSize(out n));
          }
          Thread.Sleep(2);
        }
      }catch(Exception e){Error=e;}
      finally{if(playing)client.Stop();if(format!=IntPtr.Zero)Marshal.FreeHGlobal(format);Release(capture);Release(client);Release(device);Release(enumerator);}
    }
  }

  sealed class HandheldLatest { public volatile bool Stop;public readonly object Gate=new object();public byte[] Jpeg;public Exception Error; }
  static byte[] EncodeJpeg(Bitmap image,ImageCodecInfo codec,int quality,out int usedQuality){
    usedQuality=quality;
    for(int q=quality;;q=Math.Max(15,q-10)){
      using(var ms=new MemoryStream())using(var ep=new EncoderParameters(1)){
        ep.Param[0]=new EncoderParameter(System.Drawing.Imaging.Encoder.Quality,(long)q);
        image.Save(ms,codec,ep);if(ms.Length<=MaxJpeg){usedQuality=q;return ms.ToArray();}
      }if(q==15)return null;
    }
  }
  static void CaptureHandheld(HandheldLatest latest,int monitor,bool stretch){
    try{
      Rectangle b=SelectedScreen(monitor).Bounds;ImageCodecInfo codec=null;
      foreach(var c in ImageCodecInfo.GetImageEncoders())if(c.FormatID==ImageFormat.Jpeg.Guid){codec=c;break;}
      if(codec==null)throw new IOException("Windows JPEG encoder unavailable");
      int W=HandheldWidth==200||HandheldWidth==240||HandheldWidth==280||HandheldWidth==320?HandheldWidth:400,H=W*3/5;
      using(var full=new Bitmap(b.Width,b.Height,PixelFormat.Format32bppRgb))using(var fg=Graphics.FromImage(full))
      using(var image=new Bitmap(W,H,PixelFormat.Format32bppRgb))using(var g=Graphics.FromImage(image))
      using(var rotated=new Bitmap(H,W,PixelFormat.Format32bppRgb))using(var rg=Graphics.FromImage(rotated))
      using(var dualImage=new Bitmap(W+H*4/3,H,PixelFormat.Format32bppRgb))using(var dg=Graphics.FromImage(dualImage))
      using(var dualRotated=new Bitmap(H,W+H*4/3,PixelFormat.Format32bppRgb))using(var drg=Graphics.FromImage(dualRotated)){
        g.CompositingMode=CompositingMode.SourceCopy;g.InterpolationMode=InterpolationMode.Bilinear;
        Rectangle basis=new Rectangle(0,0,W,H);if(!stretch){double scale=Math.Min((double)W/b.Width,(double)H/b.Height);int w=(int)Math.Round(b.Width*scale),h=(int)Math.Round(b.Height*scale);basis=new Rectangle((W-w)/2,(H-h)/2,w,h);}
        byte[] pixels=new byte[W*H*4];
        int quality=HandheldQuality;
        while(!latest.Stop){
          if(!dsConnected){lock(latest.Gate){latest.Jpeg=null;}Thread.Sleep(50);continue;}
          var timer=Stopwatch.StartNew();int budget=Math.Max(1800,Math.Min(MaxJpeg,HandheldBudgetKbps*1000/8/Math.Max(20,Math.Min(HandheldFps,dsObservedFps+4))));Rectangle target=ApplyGeometry(basis,View,W,H);g.Clear(Color.Black);
          if(NativeFrameSource!=null){if(!ReadNative(g,target)){Thread.Sleep(5);continue;}}else if(LegacyCapture||!DirectCapture(g,b,target)){fg.CopyFromScreen(b.Location,Point.Empty,b.Size,CopyPixelOperation.SourceCopy);g.DrawImage(full,target,new Rectangle(0,0,b.Width,b.Height),GraphicsUnit.Pixel);}
          lock(drawingGate){drawingSource=b;drawingTarget=target;drawingW=W;drawingH=H;}
          if(ShowCursor){var bd=image.LockBits(new Rectangle(0,0,W,H),ImageLockMode.ReadWrite,PixelFormat.Format32bppRgb);try{for(int y=0;y<H;y++)Marshal.Copy(IntPtr.Add(bd.Scan0,y*bd.Stride),pixels,y*W*4,W*4);DrawCursor(pixels,b,target,W,H);for(int y=0;y<H;y++)Marshal.Copy(pixels,y*W*4,IntPtr.Add(bd.Scan0,y*bd.Stride),W*4);}finally{image.UnlockBits(bd);}}
          rg.CompositingMode=CompositingMode.SourceCopy;rg.InterpolationMode=InterpolationMode.NearestNeighbor;
          Bitmap encodeImage=rotated;bool dual=false;
          Func<Bitmap> bottom=BottomFrameSource;
          if(bottom!=null){using(Bitmap lower=bottom()){
            if(lower!=null){
              int bw=H*4/3;dg.CompositingMode=CompositingMode.SourceCopy;dg.InterpolationMode=InterpolationMode.Bilinear;dg.Clear(Color.Black);
              dg.DrawImageUnscaled(image,0,0);
              double scale=Math.Min((double)bw/lower.Width,(double)H/lower.Height);
              int lw=Math.Max(1,(int)Math.Round(lower.Width*scale)),lh=Math.Max(1,(int)Math.Round(lower.Height*scale));
              Rectangle dest=new Rectangle(W+(bw-lw)/2,(H-lh)/2,lw,lh);
              dg.DrawImage(lower,dest,new Rectangle(0,0,lower.Width,lower.Height),GraphicsUnit.Pixel);
              drg.CompositingMode=CompositingMode.SourceCopy;drg.InterpolationMode=InterpolationMode.NearestNeighbor;
              drg.DrawImage(dualImage,new Point[]{new Point(H,0),new Point(H,W+bw),new Point(0,0)},new Rectangle(0,0,W+bw,H),GraphicsUnit.Pixel);
              encodeImage=dualRotated;dual=true;
            }
          }}
          if(!dual)rg.DrawImage(image,new Point[]{new Point(H,0),new Point(H,W),new Point(0,0)},new Rectangle(0,0,W,H),GraphicsUnit.Pixel);
          int usedQuality;byte[] jpg=EncodeJpeg(encodeImage,codec,quality,out usedQuality);dsActualQuality=usedQuality;
          Interlocked.Increment(ref dsCaptured);
          if(jpg==null){Interlocked.Increment(ref dsSkipped);quality=15;}
          else{dsJpegSize=jpg.Length;quality=usedQuality;if(jpg.Length>budget)quality=Math.Max(15,quality-Math.Max(1,Math.Min(12,(jpg.Length-budget)*15/budget)));else if(jpg.Length<budget*8/10)quality=Math.Min(HandheldQuality,quality+1);}
          lock(latest.Gate){latest.Jpeg=jpg;}
          int remain=(int)(1000.0/HandheldFps-timer.ElapsedMilliseconds);if(remain>0)Thread.Sleep(remain);
        }
      }
    }catch(Exception e){lock(latest.Gate){latest.Error=e;}}
  }
  static void SendHandheld(SerialPort usb,HandheldLatest latest,Queue<Pending> pending){
    if(!dsConnected||dsPending!=0||latest==null||!creditKnown||dsCredit==dsUsedCredit)return;
    // Keep newest capture, but avoid flooding the bridge with frames the handheld cannot display.
    int uploadFps=Math.Min(HandheldFps,Math.Max(20,dsObservedFps+8));
    if(NowMs()-dsLastUpload<1000/uploadFps)return;
    int queued=0;foreach(Pending p in pending)queued+=p.Bytes;
    byte[] jpg;lock(latest.Gate){if(latest.Error!=null)throw new IOException("3DS capture failed",latest.Error);jpg=latest.Jpeg;if(jpg==null||queued+jpg.Length+12>MaxOutstanding)return;latest.Jpeg=null;}
    byte[] wire=new byte[12+jpg.Length];wire[0]=66;wire[1]=68;wire[2]=52;wire[3]=53;uint id=++dsSeq;if(id==0)id=++dsSeq;Put32(wire,4,id);Put32(wire,8,(uint)jpg.Length);Buffer.BlockCopy(jpg,0,wire,12,jpg.Length);
    dsUsedCredit=dsCredit;dsPending=id;dsBytes=wire.Length;dsLastUpload=dsSentAt=NowMs();WriteUSB(usb,wire,"3DS JPEG upload");
  }
  static void WaitHandheld(SerialPort usb,Queue<Pending> pending,ref int displayed,ref long bytes){
    while(dsPending!=0){if(NowMs()-dsSentAt>9000)throw new IOException("3DS upload ACK timed out");if(usb.BytesToRead<5){Thread.Sleep(2);continue;}byte[] m=ReadRecord(usb,1000);if(!Diagnostic(m))AcceptAck(m,pending,ref displayed,ref bytes);}
  }
  static void RunPipeline(SerialPort usb,uint key,int monitor,bool stretch){
    var latest=new Latest();
    var worker=new Thread(delegate(){try{Capture(latest,monitor,stretch);}catch(Exception e){lock(latest.Gate){latest.Error=e;}latest.Ready.Set();}});
    worker.IsBackground=true;if(!HandheldOnly)worker.Start();
    ReleaseMouse();mouseAt=0;mouseRemainderX=mouseRemainderY=0;lastDualToken=-1;lastDualAt=0;lock(drawingGate){drawingW=drawingH=0;}dsLastUpload=0;dsAudioOnline=false;dsConnected=false;dsSeq=dsPending=dsCredit=dsUsedCredit=0;dsObservedFps=30;psramFlags=clientTiming=sendTiming=0;creditKnown=memKnown=false;psramKiB=psramTotalKiB=crtQueued=crtQueuePeak=s3Reset=0;dsBytes=dsUploaded=0;dsDiag=false;dsDiagAt=0;dsStage=dsStations=dsFailure=dsPeer=dsRequests=dsReceived=dsPublished=dsDelivered=dsDecoded=dsBad=dsLastSeq=0;dsErr=0;netFlags=netLeases=netIP=netDNS=netHTTP=0;dsCaptured=dsSkipped=0;dsJpegSize=0;
    HandheldLatest handheld=null;Thread dsWorker=null;
    if(Handheld||HandheldOnly){handheld=new HandheldLatest();dsWorker=new Thread(delegate(){CaptureHandheld(handheld,monitor,stretch);});dsWorker.IsBackground=true;dsWorker.Start();}
    Wasapi54 audio=null;Thread audioWorker=null;
    if(HandheldAudio&&handheld!=null){audio=new Wasapi54();audioWorker=new Thread(audio.Run);audioWorker.IsBackground=true;audioWorker.SetApartmentState(ApartmentState.MTA);audioWorker.Start();}
    uint audioSeq=0;
    var pending=new Queue<Pending>();byte[] previous=null;int displayed=0;uint seq=0;long bytes=0;
    uint previousDisplayed=0;bool displayBaseline=false;var stats=Stopwatch.StartNew();usbWriteMs=0;sentFrames=0;crtParse=crtRender=-1;tcpBusy=queuePeak=crtHeap=s3Heap=s3MinHeap=-1;
    Help();
    if(handheld!=null)Console.WriteLine("Streaming Deck | connect the 3DS to the S3 Wi-Fi | 192.168.83.1:4778 | Game mode uses one in-flight frame");else Console.WriteLine("3DS mode OFF: use Start-CRT-and-3DS.cmd or Start-3DS-Only.cmd to enable it.");
    try{
      while(true){
        if(mouseButtons!=0&&NowMs()-mouseAt>250)ReleaseMouse();
        bool changed,forceSave;bool running=Controls(out changed,out forceSave);
        if(changed){dirty=true;changedAt=NowMs();PrintSettings("applied; autosave pending");lock(latest.Gate){latest.Frame=null;}}
        if(forceSave||(!running&&dirty)||(dirty&&NowMs()-changedAt>=2500)){
          while(pending.Count>0)ReadAck(usb,pending,ref displayed,ref bytes);
          WaitHandheld(usb,pending,ref displayed,ref bytes);
          if(SaveSettings(usb))dirty=false;else changedAt=NowMs()+5000;
        }
        if(!running){
          while(pending.Count>0)ReadAck(usb,pending,ref displayed,ref bytes);
          WaitHandheld(usb,pending,ref displayed,ref bytes);
          WriteUSB(usb,System.Text.Encoding.ASCII.GetBytes("BC43"),"graceful stop");
          byte[] stop=ReadMessage(usb,3000);if(stop[0]!='S'||System.Text.Encoding.ASCII.GetString(stop,1,4)!="STOP")throw new IOException("Invalid stop response");
          break;
        }
        // Drain already available complete records, including telemetry when no ACK is pending.
        while(usb.BytesToRead>=5){byte[] m=ReadRecord(usb,1000);if(!Diagnostic(m))AcceptAck(m,pending,ref displayed,ref bytes);}
        if(dsPending!=0&&NowMs()-dsSentAt>3500)throw new IOException("3DS upload ACK timed out");
        if(handheld!=null&&dsDiag&&NowMs()-dsDiagAt>5000)throw new IOException("S3 telemetry stalled; restarting USB session");
        if(handheld!=null){lock(handheld.Gate){if(handheld.Error!=null)throw new IOException("3DS capture failed",handheld.Error);}SendHandheld(usb,handheld,pending);}
        if(audio!=null){if(audio.Error!=null&&!audio.Reported){Console.WriteLine("Audio unavailable: "+audio.Error.Message);audio.Reported=true;}int outstanding=dsBytes;foreach(Pending item in pending)outstanding+=item.Bytes;for(int burst=0;dsAudioOnline&&burst<3&&outstanding+1932<=MaxOutstanding;burst++){byte[] pcm=audio.Take();if(pcm==null)break;byte[] wire=new byte[1932];wire[0]=66;wire[1]=65;wire[2]=53;wire[3]=52;Put32(wire,4,++audioSeq);Put32(wire,8,1920);Buffer.BlockCopy(pcm,0,wire,12,1920);WriteUSB(usb,wire,"3DS audio upload");Interlocked.Increment(ref audio.SentPackets);}}

        // A full CRT window must not block 3DS credits, USB ACK draining or diagnostics.
        if(pending.Count>0&&NowMs()-pending.Peek().SentAt>9000)throw new IOException("CRT display ACK timed out after USB write completed");
        bool sentCrt=false;
        if(!HandheldOnly&&pending.Count<Window){
          byte[] frame=null;Exception error=null;
          lock(latest.Gate){frame=latest.Frame;latest.Frame=null;error=latest.Error;}
          if(error!=null)throw new Exception("Screen capture failed",error);
          if(frame!=null){
            uint id=seq+1;byte[] wire=BuildWire(frame,key,id,previous);
            if(wire.Length>MaxWire)throw new IOException("Frame exceeds protocol maximum");
            int queued=dsBytes;foreach(Pending item in pending)queued+=item.Bytes;
            // Keep the original wire budget. A large single frame is allowed only alone.
            if(queued==0||queued+wire.Length<=MaxOutstanding){SendFrame(usb,wire,id,pending,ref displayed,ref bytes);seq=id;previous=frame;sentCrt=true;}
            // Otherwise discard this untransmitted capture, not a queued delta. The
            // next capture is encoded against the last actually transmitted frame.
          }
        }
        if(!sentCrt)Thread.Sleep(HandheldOnly?1:2);
        if(stats.ElapsedMilliseconds>=2000){
          if(audio!=null)Console.WriteLine("3DS audio | captured {0} | sent {1} | host drops {2}",Interlocked.Read(ref audio.CapturedPackets),Interlocked.Read(ref audio.SentPackets),Interlocked.Read(ref audio.DroppedPackets));
          int dropped;double captureMs;lock(latest.Gate){dropped=latest.Dropped;latest.Dropped=0;captureMs=latest.CaptureMs;}
          if(!HandheldOnly)Console.WriteLine("ACKed updates {0:F1} FPS | {1:F2} Mbit/s | payload {2:F1} KB | capture {3:F1} ms | stale captures {4} | in flight {5}",displayed*1000.0/stats.ElapsedMilliseconds,bytes*8.0/stats.ElapsedMilliseconds/1000.0,bytes/1024.0/Math.Max(1,displayed),captureMs,dropped,pending.Count);
          if(!HandheldOnly)Console.WriteLine("USB complete-frame write {0:F1} ms | frames sent {1}",usbWriteMs/Math.Max(1,sentFrames),sentFrames);
          if(!HandheldOnly)Console.WriteLine("Stages | TCP send busy {0}% | S3 USB queue peak {1} bytes | CRT parse+render {2:F1} ms | render {3:F1} ms | RSSI {4} dBm | CRT heap {5} KiB | S3 heap {6}/{7} KiB (current/min)",tcpBusy,queuePeak,crtParse,crtRender,crtRssi,crtHeap,s3Heap,s3MinHeap);
          if(handheld!=null){
            if(HandheldOnly)Console.WriteLine("S3 memory | PSRAM {0}/{1} KiB free/total | reset reason {2} | 3DS credit {3}/{4}",psramKiB,psramTotalKiB,s3Reset,dsUsedCredit,dsCredit);
            else Console.WriteLine("S3 memory | PSRAM {0}/{6} KiB free/total | CRT queue {1}/{2} bytes (current/peak) | reset reason {3} | 3DS credit {4}/{5}",psramKiB,crtQueued,crtQueuePeak,s3Reset,dsUsedCredit,dsCredit,psramTotalKiB);
            Console.WriteLine("3DS timing | S3 TCP write {0} ms | 3DS receive {1} ms (body {2}) | decode {3} ms | render {4} ms",sendTiming,clientTiming&255,clientTiming>>24,(clientTiming>>8)&255,(clientTiming>>16)&255);
            Console.WriteLine("PSRAM init flags 0x{0:X2} (board=1, support=2, found=4, init OK=8, boot init=16, octal=32, quad=64)",psramFlags);
            Console.WriteLine("3DS USB | queue peak {0} bytes | S3 heap {1}/{2} KiB (current/min) | pending age {3} ms",queuePeak,s3Heap,s3MinHeap,dsPending==0?0:NowMs()-dsSentAt);
            if(dsDiag){if(displayBaseline){double fps=unchecked(dsDecoded-previousDisplayed)*1000.0/stats.ElapsedMilliseconds;dsObservedFps=(int)Math.Max(1,Math.Min(60,fps));Console.WriteLine("3DS displayed {0:F1} FPS",fps);}previousDisplayed=dsDecoded;displayBaseline=true;}
            Console.WriteLine("3DS PC | capture attempts {0} | oversize skipped {1} | latest JPEG {2} bytes | uploads {3:F1}/s | pending seq {4} | quality {5}",Interlocked.Read(ref dsCaptured),Interlocked.Read(ref dsSkipped),dsJpegSize,dsUploaded*1000.0/stats.ElapsedMilliseconds,dsPending,dsActualQuality);
            if(!dsDiag||NowMs()-dsDiagAt>5000)Console.WriteLine("3DS S3 | NO recent S3 telemetry; check firmware / USB connection");
            else {Console.WriteLine("3DS S3 | {0} | stations {1} | peer {2} | last error {3} ({4})",DsName(DsStages,dsStage),dsStations,DsIP(dsPeer),DsName(DsFailures,dsFailure),dsErr);
              Console.WriteLine("3DS network | DHCP {0} | DNS {1} | HTTP {2} | leases {3} | last IP {4} | DNS replies {5} | local probe requests {6}",(netFlags&1)!=0?"OK":"not verified",(netFlags&2)!=0?"listening":"OFF",(netFlags&4)!=0?"listening":"OFF",netLeases,DsIP(netIP),netDNS,netHTTP);
              Console.WriteLine("3DS path totals (since S3 boot) | stream starts / legacy requests {0} | USB JPEG {1} | published {2} | TCP sent {3} | displayed {4} | decode failed {5} | last input seq {6}",dsRequests,dsReceived,dsPublished,dsDelivered,dsDecoded,dsBad,dsLastSeq);}
          }dsUploaded=0;
          usbWriteMs=0;sentFrames=0;displayed=0;bytes=0;stats.Restart();
        }
      }
    }finally{if(audio!=null){audio.Stop=true;audioWorker.Join(2000);}dsAudioOnline=false;ReleaseMouse();latest.Stop=true;latest.Ready.Set();if(HandheldOnly||worker.Join(2000))latest.Ready.Dispose();if(handheld!=null){handheld.Stop=true;dsWorker.Join(2000);}}
  }
  [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr window);
  [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr window,IntPtr dc);
  [DllImport("gdi32.dll")] static extern int SetStretchBltMode(IntPtr dc,int mode);
  [DllImport("gdi32.dll")] static extern bool SetBrushOrgEx(IntPtr dc,int x,int y,IntPtr old);
  [DllImport("gdi32.dll")] static extern bool StretchBlt(IntPtr dst,int x,int y,int w,int h,IntPtr src,int sx,int sy,int sw,int sh,uint rop);
  // Scale in GDI directly into the tiny bitmap when the display driver supports it.
  // Fall back to the working R32 capture path on failure.
  static bool DirectCapture(Graphics g,Rectangle source,Rectangle target){
    IntPtr screen=GetDC(IntPtr.Zero);if(screen==IntPtr.Zero)return false;
    IntPtr dest=IntPtr.Zero;
    try{dest=g.GetHdc();SetStretchBltMode(dest,4);SetBrushOrgEx(dest,0,0,IntPtr.Zero);
      return StretchBlt(dest,target.X,target.Y,target.Width,target.Height,screen,source.X,source.Y,source.Width,source.Height,0x00CC0020u);
    }finally{if(dest!=IntPtr.Zero)g.ReleaseHdc(dest);ReleaseDC(IntPtr.Zero,screen);}
  }
  static void Capture(Latest latest,int monitor,bool stretch) {
    Rectangle b=SelectedScreen(monitor).Bounds;
      using(var full=new Bitmap(b.Width,b.Height,PixelFormat.Format32bppRgb))
      using(var fg=Graphics.FromImage(full)) {
       while(!latest.Stop){int mode=Mode,W=Widths[mode],H=Heights[mode],N=W*H*3/4;
       using(var small=new Bitmap(W,H,PixelFormat.Format32bppRgb))
       using(var sg=Graphics.FromImage(small)) {
        sg.CompositingMode=CompositingMode.SourceCopy;
        sg.InterpolationMode=InterpolationMode.Bilinear;
        sg.PixelOffsetMode=PixelOffsetMode.Half;
        var basis=new Rectangle(0,0,W,H);
        if(!stretch&&!ColorTest){double scale=Math.Min(4.0/b.Width,3.0/b.Height);int w=Math.Max(1,(int)Math.Round(b.Width*scale*W/4.0)),h=Math.Max(1,(int)Math.Round(b.Height*scale*H/3.0));basis=new Rectangle((W-w)/2,(H-h)/2,w,h);}
        byte[] pixels=new byte[W*H*4];var frame=Stopwatch.StartNew();
        byte[] history=new byte[W*H*3];Quantizer prevQuant=null;byte[] prevTone=null;Geometry prevView=null;int prevProfile=-1;
        while(!latest.Stop&&mode==Mode){
          frame.Restart();byte[] packet=new byte[16+N];Geometry view=View;Rectangle target=ApplyGeometry(basis,view,W,H);
          if(ColorTest){
            sg.Clear(Color.Black);
            for(int i=0;i<64;i++){int x=target.Left+(i%8)*target.Width/8,y=target.Top+(i/8)*target.Height/8;
              int x2=target.Left+(i%8+1)*target.Width/8,y2=target.Top+(i/8+1)*target.Height/8;
              using(var brush=new SolidBrush(Color.FromArgb((i&3)*85,((i>>2)&3)*85,((i>>4)&3)*85)))sg.FillRectangle(brush,x,y,x2-x,y2-y);}

          }else{
            sg.Clear(Color.Black);
            if(NativeFrameSource!=null){if(!ReadNative(sg,target)){Thread.Sleep(5);continue;}}else if(LegacyCapture||!DirectCapture(sg,b,target)){
              fg.CopyFromScreen(b.Location,Point.Empty,b.Size,CopyPixelOperation.SourceCopy);
              sg.DrawImage(full,target,new Rectangle(0,0,b.Width,b.Height),GraphicsUnit.Pixel);
            }
          }
          var bd=small.LockBits(new Rectangle(0,0,W,H),ImageLockMode.ReadOnly,PixelFormat.Format32bppRgb);
          try{if(bd.Stride==W*4)Marshal.Copy(bd.Scan0,pixels,0,pixels.Length);else for(int y=0;y<H;y++)Marshal.Copy(IntPtr.Add(bd.Scan0,y*bd.Stride),pixels,y*W*4,W*4);}finally{small.UnlockBits(bd);}
          if(!ColorTest)DrawCursor(pixels,b,target,W,H);
          int dest=16;byte[] tone=ColorTest?IdentityTone:Tone;int profile=ColorTest?0:Profile;Quantizer quant=ColorTest?TestQuant:Quant;
          if(quant!=prevQuant||tone!=prevTone||view!=prevView||profile!=prevProfile){for(int i=0;i<history.Length;i++)history[i]=255;prevQuant=quant;prevTone=tone;prevView=view;prevProfile=profile;}
          for(int y=0;y<H;y++)for(int x=0;x<W;x+=4){
            uint packed=0;
            for(int i=0;i<4;i++){
              int p=(y*W+x+i)*4;
              int red=pixels[p+2],green=pixels[p+1],blue=pixels[p];
              int luma=(77*red+150*green+29*blue+128)>>8;
              int h=(y*W+x+i)*3;
              int r=history[h]=quant.Map(tone[Correct(red,luma,profile)],history[h]);
              int g=history[h+1]=quant.Map(tone[Correct(green,luma,profile)],history[h+1]);
              int bq=history[h+2]=quant.Map(tone[Correct(blue,luma,profile)],history[h+2]);
              packed|=(uint)(r|(g<<2)|(bq<<4))<<(6*i);
            }
            packet[dest++]=(byte)packed;packet[dest++]=(byte)(packed>>8);packet[dest++]=(byte)(packed>>16);
          }
          lock(latest.Gate){if(mode==Mode){if(latest.Frame!=null)latest.Dropped++;latest.Frame=packet;latest.CaptureMs=frame.Elapsed.TotalMilliseconds;}}
          latest.Ready.Set();
          int remaining=(int)(1000.0/CaptureFps-frame.Elapsed.TotalMilliseconds);if(remaining>0)Thread.Sleep(remaining);
        }
       }
       }
      }
  }
}
'@
if($SelfTest){[BrickCapture]::QuantSelfTest();return}
Write-Host "Silly Screens R53 Windows streamer (R53 IDF S3, R41/R42/R44 CRT receiver)"
[BrickCapture]::DPI()
[BrickCapture]::ColorTest=$ColorTest.IsPresent
[BrickCapture]::LegacyCapture=$LegacyCapture.IsPresent
[BrickCapture]::ShowCursor=(-not $NoCursor.IsPresent)
[BrickCapture]::Gamma=$Gamma
[BrickCapture]::Window=$Window
[BrickCapture]::Handheld=$Handheld.IsPresent
[BrickCapture]::HandheldOnly=$HandheldOnly.IsPresent
[BrickCapture]::HandheldFps=$HandheldFps
[BrickCapture]::HandheldBudgetKbps=$HandheldBudgetKbps
[BrickCapture]::HandheldQuality=$HandheldQuality
# SingleChunk is accepted for older launchers; R42 no longer uses chunk credits.
if ($ColorTest) {Write-Host "64-color grid: R changes fastest, then G, then B"}
if (-not $ComPort) {
  $Ports=@(Get-CimInstance Win32_SerialPort -ErrorAction SilentlyContinue)
  $Esp=@($Ports | Where-Object { $_.PNPDeviceID -match 'VID_303A' -and $_.DeviceID -match '^COM[0-9]+$' })
  $Native=@($Ports | Where-Object { $_.Name -match '^USB Serial Device' -and $_.DeviceID -match '^COM[0-9]+$' })
  if($Esp.Count -eq 1){$ComPort=$Esp[0].DeviceID}
  elseif($Esp.Count -eq 0 -and $Native.Count -eq 1){$ComPort=$Native[0].DeviceID}
  if($ComPort){Write-Host "Auto-detected S3 candidate: $ComPort (verified by BrickCRT handshake)"}
  else {
    Write-Host 'No unique native USB candidate; choose the S3 port:'
    $Ports | Select-Object DeviceID,Name | Format-Table -AutoSize | Out-Host
    Write-Host ([string]::Join(', ',[System.IO.Ports.SerialPort]::GetPortNames()))
    $ComPort=Read-Host 'S3 COM port (for example COM25)'
  }
}
$ComPort=$ComPort.Trim().ToUpperInvariant()
if($ComPort -match '^[0-9]+$'){$ComPort='COM'+$ComPort}
if($ComPort -notmatch '^COM[0-9]+$'){throw 'Invalid COM port'}
if($UsbTest){[BrickCapture]::RunUsbTest($ComPort);return}
$Key=[Convert]::ToUInt32('FAF84D98',16)
$Screens=[System.Windows.Forms.Screen]::AllScreens
for($i=0;$i -lt $Screens.Length;$i++){ Write-Host ("[{0}] {1} {2}x{3} {4}" -f $i,$Screens[$i].DeviceName,$Screens[$i].Bounds.Width,$Screens[$i].Bounds.Height,$(if($Screens[$i].Primary){'Primary'}else{'Secondary'})) }
if ($ColorTest -and $Monitor -lt 0) { $Monitor=0 }
if ($Extended -and $Monitor -lt 0) {
  $Secondary=@(for($i=0;$i -lt $Screens.Length;$i++){if(-not $Screens[$i].Primary){$i}})
  if($Secondary.Count -eq 0){throw 'No extended monitor found. Install the virtual display driver, enable one monitor, and select Extend in Windows.'}
  if($Secondary.Count -eq 1){$Monitor=$Secondary[0]}else{$Monitor=[int](Read-Host 'Select secondary CRT monitor number')}
}
if ($Monitor -lt 0) { if ($Screens.Length -eq 1) { $Monitor=0 } else { $Monitor=[int](Read-Host 'Select monitor number') } }
if ($Monitor -ge $Screens.Length -or $Monitor -lt 0) { throw 'Invalid monitor index' }
if ($Extended -and $Screens[$Monitor].Primary){throw 'Extended mode cannot capture the primary monitor.'}
if ($Extended) {Write-Host ("Dedicated CRT source: {0} {1}x{2}" -f $Screens[$Monitor].DeviceName,$Screens[$Monitor].Bounds.Width,$Screens[$Monitor].Bounds.Height)}
[BrickCapture]::RunBridge($ComPort,$Key,$Monitor,$Fps,$Stretch.IsPresent)
