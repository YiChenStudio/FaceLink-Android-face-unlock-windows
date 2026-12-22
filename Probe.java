package local.facelink.test;
import android.app.*;
import android.os.*;
import android.bluetooth.*;
import android.graphics.SurfaceTexture;
import android.hardware.Camera;
import java.io.*;
import java.util.*;
import java.util.concurrent.*;
public class Probe extends Service {
 static volatile String status="服务未启动";
 static volatile String last="";
 static final java.util.concurrent.atomic.AtomicBoolean busy=new java.util.concurrent.atomic.AtomicBoolean();
 volatile BluetoothServerSocket server;
 volatile BluetoothSocket peer;
 volatile boolean stopped;
 HandlerThread worker=new HandlerThread("frame");
 Handler h;
 public IBinder onBind(android.content.Intent i){return null;}
 void report(String s){status=s;android.util.Log.i("FaceLink",s);}
 public void onCreate(){
  super.onCreate();
  getSystemService(NotificationManager.class).createNotificationChannel(new NotificationChannel("test","蓝牙测试",2));
  startForeground(1,new Notification.Builder(this,"test").setContentTitle("FaceLink 正在等待蓝牙测试").setSmallIcon(android.R.drawable.ic_menu_camera).build());
  worker.start();h=new Handler(worker.getLooper());
  new Thread(this::listen).start();
 }
 public int onStartCommand(android.content.Intent i,int f,int id){  String a=i==null?"":i.getAction();
  if("enroll".equals(a)||"verify".equals(a))new Thread(()->capture("enroll".equals(a)?'E':'V')).start();
  return START_NOT_STICKY;}
 void listen(){
  try(BluetoothServerSocket s=BluetoothAdapter.getDefaultAdapter().listenUsingRfcommWithServiceRecord("FaceLink",UUID.fromString("a65932ce-9b31-49ae-b02a-7930833b3d49"))){
   server=s;report("等待电脑连接");
   while(!stopped){
    try(BluetoothSocket b=s.accept()){
     peer=b;
     if(!b.getRemoteDevice().getAddress().equals("CONFIGURE_PC_BLUETOOTH_ADDRESS"))continue;
     report("电脑已连接");
     InputStream in=b.getInputStream();
     int c;
     while(!stopped&&(c=in.read())!=-1){
      PowerManager pm=getSystemService(PowerManager.class);
      PowerManager.WakeLock w=pm.newWakeLock(1,"FaceLink:probe");w.acquire(10000);
      try{
       String mode=pm.isInteractive()?"SCREEN_ON":"SCREEN_OFF";
       if(getSystemService(KeyguardManager.class).isKeyguardLocked())mode+=" LOCKED";
       if(c=='K'){b.getOutputStream().write("FACELINK-LAB-2\n".getBytes("US-ASCII"));continue;}
       if(c=='S'){
        byte[] nonce=new byte[32];
        new DataInputStream(in).readFully(nonce);
        String value=mode+" "+remoteVerify();
        String proof=DeviceProof.sign(nonce,value);
        report(value);
        b.getOutputStream().write((proof+"\n").getBytes("UTF-8"));
        continue;
       }
       String result=mode+" "+(c=='P'?"PONG":c=='V'?remoteVerify():c=='C'?capture(c):"INVALID");
       report(result);b.getOutputStream().write((result+"\n").getBytes("UTF-8"));
      }finally{if(w.isHeld())w.release();}
     }
    }catch(IOException e){}finally{if(!stopped)report("等待电脑连接");}
   }
  }catch(Exception e){if(!stopped){report(e.toString());stopSelf();}}
 }
 void pulse(long... pattern){
  if(!getSharedPreferences("ui",0).getBoolean("vibrate",true))return;
  try{
   Vibrator v=getSystemService(Vibrator.class);
   if(v!=null&&v.hasVibrator())v.vibrate(VibrationEffect.createWaveform(pattern,-1));
  }catch(RuntimeException e){android.util.Log.w("FaceLink","vibration unavailable",e);}
 }
 String remoteVerify(){
  pulse(0,100);
  String result=capture('V');
  if(result.startsWith("MATCH "))pulse(0,145,160,145);
  else pulse(0,480);
  return result;
 }
 String capture(int cmd){
  if(!busy.compareAndSet(false,true))return "BUSY";
  try{
   last="正在取帧，请看镜头…";
   String r=frame(cmd);
   last=r.replace("NO_FACE","未检测到人脸，请调整角度或光线").replace("MULTIPLE","请保持单人入镜").replace("TOO_FAR","请靠近摄像头").replace("ENROLLED","已录入").replace("MATCH","人脸匹配成功").replace("REJECT","相似度未达标").replace("NO_TEMPLATE","请先录入");
   return r;
  }catch(Exception e){last="处理超时，请重试";return "TIMEOUT";}
  finally{busy.set(false);}
 }
 String frame(int cmd) throws Exception{
  long t=SystemClock.elapsedRealtime();
  CompletableFuture<String> done=new CompletableFuture<>();
  h.post(new Runnable(){
   Camera cam;SurfaceTexture surface;
   void finish(String r){
    h.removeCallbacks(this);
    if(cam!=null){cam.release();cam=null;}
    if(surface!=null)surface.release();
    done.complete(r+" "+(SystemClock.elapsedRealtime()-t)+"ms");
   }
   boolean started;
   public void run(){
    if(started){finish("TIMEOUT");return;}started=true;
    try{
     Camera.CameraInfo info=new Camera.CameraInfo();
     for(int i=0;i<Camera.getNumberOfCameras();i++){
      Camera.getCameraInfo(i,info);
      if(info.facing==1){cam=Camera.open(i);break;}
     }
     if(cam==null){finish("NO_FRONT");return;}
     surface=new SurfaceTexture(false);cam.setPreviewTexture(surface);
     final int[] frames={0}; cam.setPreviewCallback((data,c)->{
            if(done.isDone()||stopped||c!=cam)return;
      if(cmd!='C' && ++frames[0]<10)return;
      c.setPreviewCallback(null);
      Camera.Size size=c.getParameters().getPreviewSize();
      if(cmd!='C'){
       cam.release();cam=null;
       try{
        if(cmd=='E' && getSystemService(KeyguardManager.class).isKeyguardLocked()){finish("LOCKED");return;}
        finish(Faces.run(Probe.this,data,size.width,size.height,info.orientation,cmd=='E'));
       }catch(Exception|LinkageError e){android.util.Log.e("FaceLink","inference",e);finish("ERROR "+e.getClass().getSimpleName());}
       return;
      }
      finish(data!=null&&data.length>0?"FRAME_OK "+size.width+"x"+size.height:"EMPTY");
     });
     cam.startPreview();h.postDelayed(this,4000);
    }catch(Exception e){finish("ERROR "+e);}
   }
  });
  return done.get(8,TimeUnit.SECONDS);
 }
 public void onDestroy(){
  stopped=true;
  try{if(server!=null)server.close();}catch(IOException ignored){}
  try{if(peer!=null)peer.close();}catch(IOException ignored){}
  h.postDelayed(()->worker.quitSafely(),5000);report("服务已停止");super.onDestroy();
 }
}









