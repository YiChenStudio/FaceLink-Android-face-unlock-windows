using System;
class ProbeTests {
 static void Main(){
  string yes="SCREEN_OFF LOCKED MATCH 0.708 1531ms";
  string[] responses={yes,"SCREEN_ON MATCH 0.750",yes.Replace("0.708","0.200"),yes+" extra",yes.Replace("0.708","1.926"),"SCREEN_ON REJECT 0.123 1243ms",yes,yes,yes,yes,yes,yes.Replace("0.708","0.500")};
  string[] expect={"FACE_ONLY_SIMULATION","INVALID_FORMAT","BELOW_THRESHOLD","INVALID_FORMAT","INVALID_SCORE","NOT_MATCHED","WRONG_USER_OR_SESSION","WRONG_USER_OR_SESSION","STALE","STALE","STALE","FACE_ONLY_SIMULATION"};
  for(int i=0;i<responses.Length;i++){
   var p=new LoginProbe(2,"test",3,100);
   var r=p.Finish(i==6?1:2,i==7?"other":"test",i==8?2:3,i!=9,i==10?101:99,responses[i]);
   if(r!=expect[i]||p.Finish(2,"test",3,true,99,yes)!="DUPLICATE")throw new Exception(i+" "+r);
  }
  Console.WriteLine("12 scenarios and 12 duplicate checks passed");
 }
}




