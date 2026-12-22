package local.facelink.test;
import android.app.*;
import android.os.*;
import android.content.*;
import android.widget.*;
import android.view.*;
public class Main extends Activity {
 TextView state,owner;
 LinearLayout box;
 Button enroll,verify,erase;
 String pending;
 int dp(int n){return (int)(n*getResources().getDisplayMetrics().density);}
 TextView label(String text,int size,int color){
  TextView t=new TextView(this);t.setText(text);t.setTextSize(size);t.setTextColor(color);t.setPadding(0,dp(8),0,dp(8));box.addView(t);return t;
 }
 Button button(String title,View.OnClickListener l){
  Button b=new Button(this);b.setText(title);b.setOnClickListener(l);box.addView(b,-1,dp(54));return b;
 }
 public void onCreate(Bundle b){
  super.onCreate(b);deleteFile("model_1.onnx");deleteFile("model_2.onnx");
  ScrollView scroll=new ScrollView(this);box=new LinearLayout(this);box.setOrientation(1);
  box.setPadding(dp(22),dp(24),dp(22),dp(24));scroll.addView(box);setContentView(scroll);
  label("FaceLink   /   07",28,0xff142c47);
  label("蓝牙 · 离线人脸比对",16,0xff00736a);
  TextView fingerprint=label("正在准备设备签名…",14,0xff00736a);
  new Thread(()->{
   try{String id=DeviceProof.prepare(this);runOnUiThread(()->fingerprint.setText("设备公钥指纹  "+id));}
   catch(Exception e){runOnUiThread(()->fingerprint.setText("设备密钥初始化失败，请重新打开应用"));}
  }).start();
  owner=label("",19,0xff142c47);
  state=label("",16,0xff164a66);state.setMinHeight(dp(90));
  label("请单人正对前摄，保持光线均匀，距离约 40–60 厘米。点击录入后保持不动。",15,0xff495968);
  enroll=button("录入本人人脸",v->request("enroll"));
  verify=button("本机比对一次",v->request("verify"));
  CheckBox vibration=new CheckBox(this);
  vibration.setText("蓝牙比对振动 · 成功两短，失败一长");
  vibration.setChecked(getSharedPreferences("ui",0).getBoolean("vibrate",true));
  vibration.setOnCheckedChangeListener((view,on)->getSharedPreferences("ui",0).edit().putBoolean("vibrate",on).apply());
  box.addView(vibration);
  button("启动蓝牙服务",v->request("start"));
  button("停止服务",v->stopService(new Intent(this,Probe.class)));
  erase=button("删除本机人脸模板",v->new AlertDialog.Builder(this).setMessage("删除后需要重新录入。").setNegativeButton("取消",null).setPositiveButton("删除",(d,i)->{
   try{Faces.erase(this);Probe.last="模板已删除";}catch(Exception e){Probe.last="删除失败";}
  }).show());
  label("模板仅在本机加密保存。电脑只能请求比对。仅作人脸匹配测试，照片也可能通过。",14,0xff586878);
 }
 void request(String action){
  pending=action;
  if(checkSelfPermission("android.permission.CAMERA")!=0)requestPermissions(new String[]{"android.permission.CAMERA"},1);
  else runProbe();
 }
 void runProbe(){startForegroundService(new Intent(this,Probe.class).setAction(pending));}
 public void onRequestPermissionsResult(int i,String[] p,int[] r){if(r.length>0&&r[0]==0)runProbe();}
 final Handler h=new Handler();
 final Runnable refresh=new Runnable(){public void run(){
  boolean has=Faces.template(Main.this).exists();
  owner.setText(has?"已录入  ·  1 人":"尚未录入人脸");
  enroll.setEnabled(!has&&!Probe.busy.get());verify.setEnabled(has&&!Probe.busy.get());erase.setEnabled(has&&!Probe.busy.get());
  state.setText(Probe.status+"\n"+Probe.last);h.postDelayed(this,300);
 }};
 protected void onResume(){super.onResume();refresh.run();}
 protected void onPause(){h.removeCallbacks(refresh);super.onPause();}
}







