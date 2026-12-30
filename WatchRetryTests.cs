using System;
class WatchRetryTests{
 static int n;
 static void Check(bool ok){if(!ok)throw new Exception("case "+n);n++;}
 static void Main(){
  var gate=new WatchRetry();
  string miss="SCREEN_OFF LOCKED NO_FACE 4000ms";
  Check(gate.Allow("DISPLAY_ON",0));
  foreach(string code in new[]{"MATCH 0.710","NO_TEMPLATE","TIMEOUT","BUSY","ERROR","REJECT","NO_FACE extra"})
   Check(!gate.Schedule(miss.Replace("NO_FACE",code),100));
  foreach(string code in new[]{"NO_FACE","TOO_FAR","BAD_FRAME","MULTIPLE","REJECT 0.201"}){
   gate.Reset();Check(gate.Schedule(miss.Replace("NO_FACE",code),100));
   Check(!gate.Allow("INPUT",99));Check(!gate.Allow("INPUT",3099));
   Check(!gate.Allow("DISPLAY_ON",4100));Check(gate.Allow("INPUT",4200));
   for(uint i=0;i<100;i++){
    uint tick=5000+i*5000;
    Check(gate.Schedule(miss,tick));
    Check(!gate.Schedule(miss,tick+1));
    Check(!gate.Allow("INPUT",tick+2999));
    Check(!gate.Allow("DISPLAY_ON",tick+3100));
    Check(gate.Allow("INPUT",tick+3500));
   }
  }
  gate.Reset();Check(gate.Schedule(miss,uint.MaxValue-99));
  Check(!gate.Allow("INPUT",2899));Check(gate.Allow("INPUT",2900));
  gate.Reset();Check(gate.Schedule(miss,50));gate.Reset();Check(gate.Allow("DISPLAY_ON",0));
  Console.WriteLine(n+" checks passed");
 }
}
