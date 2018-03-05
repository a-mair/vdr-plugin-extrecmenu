/*
 * See the README file for copyright information and how to reach the author.
 */

#include <string>
#include <vdr/interface.h>
#include <vdr/status.h>
#include <vdr/menu.h>
#include <vdr/cutter.h>
#include "myreplaycontrol.h"
#include "mymenusetup.h"
#include "tools.h"

using namespace std;

myReplayControl::myReplayControl()
{
  timesearchactive = false;
  fCallPlugin = mysetup.ReturnToPlugin;
}

myReplayControl::~myReplayControl()
{
  if (fCallPlugin) {
     mysetup.ReturnToRec = true;
     cRemote::CallPlugin("extrecmenu");
  }
}

eOSState myReplayControl::ProcessKey(eKeys Key)
{
  if (Key != kNone) {
     if (timesearchactive && mysetup.UseCutterQueue) {
        if (Key < k0 || Key > k9)
           timesearchactive = false;
        }
     else {
        if (mysetup.UseCutterQueue) {
           if (Key == kEditCut) {
              const char *filename = cReplayControl::NowReplaying();
              if (filename) {
                 if (MoveCutterThread && MoveCutterThread->IsCutting(filename))
                    Skins.Message(mtError, tr("Editing process already active!"));
//                    Skins.Message(mtError, tr("Recording already in cutter queue!"));
                 else {
                    Hide(); // save marks
                    cMarks marks;
                    cRecording Recording(filename);
                    marks.Load(filename, Recording.FramesPerSecond(), Recording.IsPesRecording());
                    if (!marks.Count())
                       Skins.Message(mtError,tr("No editing marks defined!"));
                    else if (!marks.GetNumSequences())
                       Skins.Message(mtError, tr("No editing sequences defined!"));
                    else {
                       if (!MoveCutterThread)
                          MoveCutterThread = new WorkerThread();
                       MoveCutterThread->AddToCutterQueue(filename);
                       Skins.Message(mtInfo,tr("Added recording to cutter queue"));
                       }
                    }
                 }
              return osContinue;
              }
           if (Key == kRed)
              timesearchactive = true;
           }
        }
     }
  eOSState lastState = cReplayControl::ProcessKey(Key);
  if (lastState == osRecordings)
     lastState = osEnd;
  if (lastState == osEnd && mysetup.ReturnToPlugin)
     fCallPlugin = true;
  if (Key == kBlue || Key == kStop)
     fCallPlugin = false;
  return lastState;
}
