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
  label("FaceLink   /   0.7.5",28,0xff142c47);
  label("蓝牙 · 离线人脸比对",16,0xff00736a);
  TextView fingerprint=label("正在准备设备签名…",14,0xff00736a);
  new Thread(()->{
   try{String id=DeviceProof.prepare(this);runOnUiThread(()->fingerprint.setText("设备公钥指纹  "+id));}
   catch(Exception e){runOnUiThread(()->fingerprint.setText("设备密钥初始化失败，请重新打开应用"));}
  }).start();
  TextView pc=label("",15,0xff164a66);
  showPc(pc);
  button("选择已配对的电脑",v->choosePc(pc));
  button("导出设备公开证书",v->{
   Intent intent=new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
    .setType("application/octet-stream").putExtra(Intent.EXTRA_TITLE,"FaceLink-public.cer");
   try{startActivityForResult(intent,21);}catch(ActivityNotFoundException ex){toast("请使用系统文件管理器或 USB 调试导出");}
  });
  owner=label("",19,0xff142c47);
  state=label("",16,0xff164a66);state.setMinHeight(dp(90));
  label("请单人正对前摄，保持光线均匀，距离约 40–60 厘米。点击录入后保持不动。",15,0xff495968);
  enroll=button("录入本人人脸",v->request("enroll"));
  verify=button("本机比对（最多 4 次）",v->request("verify"));
  CheckBox fast=new CheckBox(this);
  fast.setText("快速取帧 · 亮度稳定后提前比对");
  fast.setChecked(getSharedPreferences("ui",0).getBoolean("fast",true));
  fast.setOnCheckedChangeListener((v,on)->getSharedPreferences("ui",0).edit().putBoolean("fast",on).apply());
  box.addView(fast);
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
 void toast(String msg){Toast.makeText(this,msg,Toast.LENGTH_LONG).show();}
 void showPc(TextView view){
  String pc=getSharedPreferences("ui",0).getString("pc","");
  view.setText(pc.isEmpty()?"请先在系统蓝牙设置中配对电脑":"已选电脑  "+pc);
 }
 void choosePc(TextView view){
  if(getSystemService(KeyguardManager.class).isKeyguardLocked()){toast("请先解锁手机");return;}
  try{
   android.bluetooth.BluetoothAdapter a=android.bluetooth.BluetoothAdapter.getDefaultAdapter();
   if(a==null||!a.isEnabled()){toast("请先开启蓝牙");return;}
   android.bluetooth.BluetoothDevice[] devices=a.getBondedDevices().toArray(new android.bluetooth.BluetoothDevice[0]);
   if(devices.length==0){toast("请先在系统蓝牙设置中配对电脑");return;}
   String[] names=new String[devices.length];
   for(int i=0;i<devices.length;i++)names[i]=devices[i].getName()+"  "+devices[i].getAddress();
   new AlertDialog.Builder(this).setTitle("仅允许选中的电脑请求比对").setItems(names,(d,i)->{
    stopService(new Intent(this,Probe.class));
    getSharedPreferences("ui",0).edit().putString("pc",devices[i].getAddress()).apply();
    showPc(view);toast("已保存，请启动蓝牙服务");
   }).setNegativeButton("取消",null).show();
  }catch(SecurityException e){toast("请在系统设置中允许蓝牙访问");}
 }
 protected void onActivityResult(int req,int result,Intent data){
  super.onActivityResult(req,result,data);
  if(req!=21||result!=RESULT_OK||data==null||data.getData()==null)return;
  try(java.io.OutputStream out=getContentResolver().openOutputStream(data.getData(),"wt")){
   out.write(DeviceProof.store().getCertificate(DeviceProof.ALIAS).getEncoded());
   toast("已导出公开证书，请复制到电脑");
  }catch(Exception e){toast("导出失败，请等待指纹出现后重试");}
 }
 void request(String action){
  if(action.equals("start")&&getSharedPreferences("ui",0).getString("pc","").isEmpty()){toast("请先选择电脑");return;}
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
