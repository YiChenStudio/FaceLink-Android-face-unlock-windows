using System;
using System.IO;
using System.Media;
using System.Threading;
using System.Windows.Forms;
using System.Text.RegularExpressions;
partial class Link {
 volatile bool sound=true;
 string summary;
 static readonly object audioLock=new object();
 static byte[] Chime(int[] notes){
  const int rate=22050,n=3300;
  int bytes=n*notes.Length*2;
  using(var stream=new MemoryStream())
  using(var w=new BinaryWriter(stream)){
   w.Write(0x46464952);w.Write(36+bytes);w.Write(0x45564157);w.Write(0x20746d66);
   w.Write(16);w.Write((short)1);w.Write((short)1);w.Write(rate);w.Write(rate*2);
   w.Write((short)2);w.Write((short)16);w.Write(0x61746164);w.Write(bytes);
   foreach(int hz in notes)for(int i=0;i<n;i++){
    double env=Math.Min(1.0,i/160.0)*Math.Min(1.0,(n-i)/1250.0);
    w.Write((short)(8500*env*Math.Sin(2*Math.PI*hz*i/rate)));
   }
   return stream.ToArray();
  }
 }
 void Beep(params int[] tones){
  if(!sound)return;
  ThreadPool.QueueUserWorkItem(delegate{
   try{lock(audioLock){
    using(var m=new MemoryStream(Chime(tones)))
    using(var player=new SoundPlayer(m))player.PlaySync();
   }}catch(Exception e){Record("Audio error "+e.Message);}
  });
 }
 void Notice(string text){
  tray.ShowBalloonTip(6000,"FaceLink · 人脸解锁",text,ToolTipIcon.Info);
 }
 void Feedback(string result,long elapsed,bool passed,bool unlocking=false){
  var m=Regex.Match(result,@"^SCREEN_(?:ON|OFF) (?:LOCKED )?(MATCH|REJECT|NO_FACE|MULTIPLE|TOO_FAR|NO_TEMPLATE|BAD_FRAME|BUSY)\b");
  string code=m.Success?m.Groups[1].Value:"ERROR";
  if((code=="MATCH")&&!passed)code="INVALID";switch(code){
   case "MATCH":summary=unlocking?"人脸匹配成功 · 已提交 Windows 解锁":"人脸匹配成功";break;
   case "INVALID":summary="比对结果无效";break;case "REJECT":summary="人脸未匹配";break;
   case "NO_FACE":summary="未检测到人脸";break;
   case "MULTIPLE":summary="多人入镜";break;
   case "TOO_FAR":summary="请靠近前摄";break;
   case "NO_TEMPLATE":summary="请先在手机录入";break;
   case "BAD_FRAME":summary="画面质量不足";break;
   case "BUSY":summary="手机正在处理上次请求";break;
   default:summary="未收到有效比对结果";break;
  }
  summary+=" · "+(elapsed/1000.0).ToString("0.00")+" 秒";
  if(passed)Beep(660,990);else Beep(550,330);
  Record("FEEDBACK "+summary);
 }
}






