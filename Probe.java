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
  if(Faces.template(this).exists())new Thread(()->{
   try{Faces.prepare(this);}catch(Exception|LinkageError e){android.util.Log.w("FaceLink","model preload",e);}
  },"model-load").start();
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
     if(!b.getRemoteDevice().getAddress().equals(getSharedPreferences("ui",0).getString("pc","")))continue;
     report("电脑已连接");
     InputStream in=b.getInputStream();
     int c;
     while(!stopped&&(c=in.read())!=-1){
      if(!b.getRemoteDevice().getAddress().equals(getSharedPreferences("ui",0).getString("pc","")))break;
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
        long signStart=SystemClock.elapsedRealtime();
        String proof=DeviceProof.sign(nonce,value);
        android.util.Log.i("FLPerf","signMs="+(SystemClock.elapsedRealtime()-signStart));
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
   last=r.replace("BAD_FRAME","画面质量不足，请调整光线").replace("NO_FACE","未检测到人脸，请调整角度或光线").replace("MULTIPLE","请保持单人入镜").replace("TOO_FAR","请靠近摄像头").replace("ENROLLED","已录入").replace("MATCH","人脸匹配成功").replace("REJECT","相似度未达标").replace("NO_TEMPLATE","请先录入");
   return r;
  }catch(Exception e){last="处理超时，请重试";return "TIMEOUT";}
  finally{busy.set(false);}
 }
 String frame(int cmd) throws Exception{
  long t=SystemClock.elapsedRealtime();
  CompletableFuture<String> done=new CompletableFuture<>();
  h.post(new Runnable(){
   Camera cam;SurfaceTexture surface;
   int attempts,frames;
   final ExposureGate gate=new ExposureGate();
   final boolean fast=cmd=='V';

   boolean early;
   int width,height;
   long openMs,configMs,startMs,firstMs,readyMs,inferMs;
   Camera.PreviewCallback callback;
   final Runnable requestFrame=()->{
    if(done.isDone()||cam==null)return;
    if(stopped){finish("STOPPED");return;}
    try{cam.setOneShotPreviewCallback(callback);}
    catch(RuntimeException e){finish("ERROR CAMERA");}
   };
   // Some drivers ignore a callback registered before preview starts.
   final Runnable firstFrameFallback=()->{
    if(!done.isDone()&&cam!=null&&frames==0){
     android.util.Log.i("FLPerf","retry first callback");
     requestFrame.run();
    }
   };
   Camera.Size configurePreview(){
    Camera.Parameters params=cam.getParameters();
    Camera.Size initial=params.getPreviewSize();
    if(fast && initial.width>1280 && initial.width*9==initial.height*16){
     List<Camera.Size> supported=params.getSupportedPreviewSizes();
     if(supported!=null)for(Camera.Size candidate:supported){
      if(candidate.width!=1280||candidate.height!=720)continue;
      try{
       params.setPreviewSize(1280,720);
       cam.setParameters(params);
      }catch(RuntimeException e){android.util.Log.w("FaceLink","720p unavailable, keeping driver settings",e);}
      return cam.getParameters().getPreviewSize();
     }
    }
    return initial;
   }
   void closeCamera(){
    Camera c=cam;
    cam=null;
    if(c==null)return;
    try{c.setPreviewCallback(null);}catch(RuntimeException e){android.util.Log.w("FaceLink","detach callback",e);}
    try{c.stopPreview();}catch(RuntimeException e){android.util.Log.w("FaceLink","stop preview",e);}
    try{c.release();}catch(RuntimeException e){android.util.Log.w("FaceLink","release",e);}
   }
   void finish(String r){
    if(done.isDone())return;
    h.removeCallbacks(this);
    h.removeCallbacks(requestFrame);
    h.removeCallbacks(firstFrameFallback);
    // All camera operations, including the next open, stay serialized on h.
    // Only the caller doing feedback/signing may proceed while teardown runs.
    long end=SystemClock.elapsedRealtime();
    boolean overlap=fast&&!stopped;
    try{
     if(overlap)done.complete(r+" "+(end-t)+"ms");
    }finally{
     closeCamera();
     if(surface!=null)surface.release();
    }
    long closed=SystemClock.elapsedRealtime();
    long response=(overlap?end:closed)-t;
    if(!overlap)done.complete(r+" "+response+"ms");
    android.util.Log.i("FaceLink","capture finished attempts="+attempts+" status="+r.split(" ")[0]);
    android.util.Log.i("FLPerf","size="+width+"x"+height+" early="+early+" configMs="+configMs+" startMs="+startMs+" fast="+fast+" openMs="+openMs+" firstMs="+firstMs+" readyMs="+readyMs+" frames="+frames+" attempts="+attempts+" inferMs="+inferMs+" replyMs="+response+" cleanupMs="+(closed-end));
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
     openMs=SystemClock.elapsedRealtime()-t;
     surface=new SurfaceTexture(false);cam.setPreviewTexture(surface);
     Camera.Size size=configurePreview();
     width=size.width;height=size.height;
     configMs=SystemClock.elapsedRealtime()-t;
     callback=(data,c)->{
      if(done.isDone()||c!=cam)return;
      if(stopped){finish("STOPPED");return;}
      long now=SystemClock.elapsedRealtime();
      if(cmd=='V' && now-t>=VerifyRetry.LIMIT_MS){finish("TIMEOUT");return;}

      h.removeCallbacks(firstFrameFallback);
      if(data==null||data.length<(long)width*height*3/2){finish("EMPTY");return;}
      if(attempts==0){
       if(++frames==1)firstMs=now-t;
       if(cmd!='C' && !(fast?gate.ready(data,size.width,size.height):frames>=10)){
        requestFrame.run();return;
       }
       readyMs=now-t;
      }
      ++attempts;

      if(cmd!='C'){
       if(cmd=='E')closeCamera();
       try{
        if(cmd=='E' && getSystemService(KeyguardManager.class).isKeyguardLocked()){finish("LOCKED");return;}
        String result=Faces.run(Probe.this,data,size.width,size.height,info.orientation,cmd=='E');
        long end=SystemClock.elapsedRealtime();
        inferMs+=end-now;
        if(stopped){finish("STOPPED");return;}
        if(cmd=='V' && end-t>=VerifyRetry.LIMIT_MS){finish("TIMEOUT");return;}
        if(VerifyRetry.again(cmd,result,attempts,end-t)){
         h.postDelayed(requestFrame,fast?260:VerifyRetry.DELAY_MS);
         last=VerifyRetry.hint(result)+"，准备第 "+(attempts+1)+"/"+VerifyRetry.MAX+" 次比对";
         return;
        }
        finish(result);
       }catch(Exception|LinkageError e){android.util.Log.e("FaceLink","inference",e);finish("ERROR "+e.getClass().getSimpleName());}
       return;
      }
      finish(data!=null&&data.length>0?"FRAME_OK "+size.width+"x"+size.height:"EMPTY");
     };
     if(fast){
      try{cam.setOneShotPreviewCallback(callback);early=true;}
      catch(RuntimeException e){android.util.Log.w("FaceLink","using late callback",e);}
     }
     cam.startPreview();
     startMs=SystemClock.elapsedRealtime()-t;
     if(early)h.postDelayed(firstFrameFallback,1200);
     else requestFrame.run();
     if(!done.isDone())h.postDelayed(this,cmd=='V'?Math.max(0,VerifyRetry.LIMIT_MS-startMs):4000);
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

// One verification request, one final response. Enrollment never retries.
final class VerifyRetry {
 static final int MAX=4, DELAY_MS=450, LIMIT_MS=7000;
 static boolean again(int cmd,String result,int attempts,long elapsed){
  return cmd=='V' && attempts<MAX && elapsed+DELAY_MS+500<LIMIT_MS &&
    (result.equals("NO_FACE")||result.equals("TOO_FAR")||
     result.equals("BAD_FRAME")||result.startsWith("REJECT "));
 }
 static String hint(String result){
  if(result.equals("TOO_FAR"))return "请靠近镜头";
  if(result.equals("BAD_FRAME"))return "请调整光线";
  if(result.equals("NO_FACE"))return "未检测到人脸，请看镜头";
  return "相似度不足，请正对镜头";
 }
}
