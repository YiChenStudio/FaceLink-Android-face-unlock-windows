using System.Text.RegularExpressions;

// Called under the watcher lock. Input timestamps and Environment.TickCount
// share the Windows uptime clock, including its 32-bit wrap-around.
internal sealed class WatchRetry {
 const int Delay=3000;
 static readonly Regex Miss=new Regex(@"\ASCREEN_(?:ON|OFF) (?:LOCKED )?(?:NO_FACE|TOO_FAR|BAD_FRAME|MULTIPLE|REJECT -?[01]\.[0-9]{3}) [0-9]{1,5}ms\z",RegexOptions.CultureInvariant);
 bool spent,waiting;
 uint since;
 internal void Reset(){spent=waiting=false;}
 internal bool Schedule(string signedResult,uint tick){
  if(spent||!Miss.IsMatch(signedResult))return false;
  spent=waiting=true;since=tick;return true;
 }
 internal bool Allow(string reason,uint input){
  if(!waiting)return true;
  if(reason!="INPUT"||unchecked((int)(input-since))<Delay)return false;
  waiting=false;
  return true;
 }
}
