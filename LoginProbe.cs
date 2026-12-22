using System;
using System.Globalization;
using System.Text.RegularExpressions;

// Diagnostic only. No authentication or credential submission.
internal sealed class LoginProbe {
 readonly int session;
 readonly string sid;
 readonly long deadline;
 readonly int generation;
 bool completed;
 public LoginProbe(int session,string sid,int generation,long deadline){
  this.session=session;this.sid=sid;this.generation=generation;this.deadline=deadline;
 }
 internal static readonly Regex Frame=new Regex(@"\ASCREEN_(ON|OFF) (LOCKED )?(MATCH) ([01]\.[0-9]{3}) [0-9]{1,5}ms\z",RegexOptions.CultureInvariant);
 internal static string Evaluate(string response){
  var m=Frame.Match(response);
  if(!m.Success)return response.Contains(" MATCH ")?"INVALID_FORMAT":"NOT_MATCHED";
  decimal score=decimal.Parse(m.Groups[4].Value,CultureInfo.InvariantCulture);
  if(score>1)return "INVALID_SCORE";
  return score>=0.50m?"FACE_ONLY_SIMULATION":"BELOW_THRESHOLD";
 }
 public string Finish(int current,string user,int epoch,bool locked,long now,string response){
  if(completed)return "DUPLICATE";
  completed=true;
  if(session!=current||string.IsNullOrEmpty(sid)||user!=sid)return "WRONG_USER_OR_SESSION";
  if(generation!=epoch||!locked||now>deadline)return "STALE";
  return Evaluate(response);
 }
}

