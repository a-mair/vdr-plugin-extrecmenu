/*
 * See the README file for copyright information and how to reach the author.
 */

#include <sys/statvfs.h>
#include <string>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <vdr/interface.h>
#include <vdr/videodir.h>
#include <vdr/status.h>
#include <vdr/plugin.h>
#include <vdr/cutter.h>
#include <vdr/menu.h>
#include "myreplaycontrol.h"
#include "mymenurecordings.h"
#include "mymenusetup.h"
#include "mymenucommands.h"
#include "tools.h"

#define DISKSPACECHEK     5 // seconds between disk space checks

using namespace std;

// --- myMenuRecording --------------------------------------------------------
// this class is mostly a copy of VDR's cMenuRecording class, I only adjusted
// the Display()-method
// ----------------------------------------------------------------------------

class myMenuRecording : public cOsdMenu {
private:
  const cRecording *recording;
  cString originalFileName;
#if VDRVERSNUM >= 20301
  cStateKey recordingsStateKey;
#else
  int recordingsState;
#endif
  bool withButtons;
  bool RefreshRecording(void);
  eOSState Play();
  eOSState Rewind();
public:
  myMenuRecording(const cRecording *Recording, bool WithButtons = false);
  virtual void Display(void);
  virtual eOSState ProcessKey(eKeys Key);
#ifdef USE_GRAPHTFT
  virtual const char* MenuKind(){return "MenuExtRecording";}
#endif
};

myMenuRecording::myMenuRecording(const cRecording *Recording, bool WithButtons)
:cOsdMenu(trVDR("Recording info"))
{
  if (mysetup.SetRecordingCat){
    SetMenuCategory(mcRecordingInfo);
  }
  recording = Recording;
  originalFileName = recording->FileName();
  withButtons = WithButtons;
  if(withButtons)
    SetHelp(tr("Button$Play"), tr("Button$Rewind"), NULL, tr("Button$Back"));
}

bool myMenuRecording::RefreshRecording(void)
{
#if VDRVERSNUM >= 20301
  if (const cRecordings *Recordings = cRecordings::GetRecordingsRead(recordingsStateKey)) {
#else
  if (cRecordings.StateChanged(recordingsState)) {
#endif
     if ((recording = Recordings->GetByName(originalFileName)) != NULL)
        Display();
     else {
#if VDRVERSNUM >= 20301
        recordingsStateKey.Remove();
#endif
        Skins.Message(mtWarning, tr("Recording vanished!"));
        return false;
        }
#if VDRVERSNUM >= 20301
     recordingsStateKey.Remove();
#endif
     }
  return true;
}

void myMenuRecording::Display(void)
{
  if (HasSubMenu()) {
     SubMenu()->Display();
     return;
     }
  cOsdMenu::Display();

#ifdef USE_GRAPHTFT
  cStatus::MsgOsdSetRecording(recording);
#endif

  if (mysetup.UseVDRsRecInfoMenu) {
     DisplayMenu()->SetRecording(recording);
     if (recording->Info()->Description())
        cStatus::MsgOsdTextItem(recording->Info()->Description());
     }
  else {
     stringstream text;
     time_t start = recording->Start();
     text << *DateString(start) << ", " << *TimeString(start) << "\n\n";

     if (recording->Info()->Title()) {
        text << recording->Info()->Title() << "\n\n";
        if (recording->Info()->Description())
           text << recording->Info()->Description() << "\n\n";
        }

    string recname = recording->Name();
    string::size_type i = recname.rfind('~');
    if (i != string::npos)
       text << tr("Name") << ": " << recname.substr(i+1,recname.length()) << "\n"
            << tr("Path") << ": " << recname.substr(0,i) << "\n";
    else
       text << tr("Name") << ": " << recname << "\n";

#if VDRVERSNUM >= 20301
    LOCK_CHANNELS_READ
    const cChannel *channel = Channels->GetByChannelID(((cRecordingInfo*)recording->Info())->ChannelID());
#else
    cChannel *channel = Channels.GetByChannelID(((cRecordingInfo*)recording->Info())->ChannelID());
#endif
    if (channel)
       text << tr("Channel") << ": " << *ChannelString(channel,0) << "\n";

    int recmb = DirSizeMB(recording->FileName());
    if (recmb<0)
       recmb = 0;
    if (recmb > 1023)
       text << tr("Size") << ": " << setprecision(3) << recmb/1024.0 << " GB\n";
    else
       text << tr("Size") << ": " << recmb << " MB\n";

    int prio = recording->Priority();
    int lft = recording->Lifetime();
    text << trVDR("Priority") << ": " << prio << "\n";
    text << trVDR("Lifetime") << ": " << lft << "\n";

    DisplayMenu()->SetText(text.str().c_str(), false);
    cStatus::MsgOsdTextItem(text.str().c_str());
    }
}

eOSState myMenuRecording::ProcessKey(eKeys Key)
{
  if (HasSubMenu())
     return cOsdMenu::ProcessKey(Key);
  else if (!RefreshRecording())
     return osBack; // the recording has vanished, so close this menu
  switch (int(Key)) {
    case kUp|k_Repeat:
    case kUp:
    case kDown|k_Repeat:
    case kDown:
    case kLeft|k_Repeat:
    case kLeft:
    case kRight|k_Repeat:
    case kRight:
                  DisplayMenu()->Scroll(NORMALKEY(Key) == kUp || NORMALKEY(Key) == kLeft, NORMALKEY(Key) == kLeft || NORMALKEY(Key) == kRight);
                  cStatus::MsgOsdTextItem(NULL, NORMALKEY(Key) == kUp || NORMALKEY(Key) == kLeft);
                  return osContinue;
    case kInfo:   return osBack;
    default: break;
    }

  eOSState state = cOsdMenu::ProcessKey(Key);

  if (state == osUnknown) {
    switch (Key) {
      case kRed:    if (withButtons)
                       Key=kOk;
      case kGreen:  if (!withButtons)
                       break;
                    cRemote::Put(Key, true);
      case kBlue:
      case kOk:     return osBack;
      default: break;
      }
    }
  return state;
}

// --- myMenuRecordingItem ---------------------------------------------------
#if VDRVERSNUM >= 20301
myMenuRecordingItem::myMenuRecordingItem(const cRecording *Recording, int Level)
#else
myMenuRecordingItem::myMenuRecordingItem(cRecording *Recording, int Level)
#endif
{
  recording = Recording;
  level = Level;
  name = NULL;
  totalEntries = newEntries = 0;
  isdvd = false;
  ishdd = false;
  dirismoving = true;
  filename = Recording->FileName();
  int savedlevel = level;
  // get the level of this recording
  level = 0;
  const char *s = Recording->Name();
  while (*++s) {
     if (*s == '~')
        level++;
     }
  // create the title of this item
  if (Level < level) { // directory entry
     s = Recording->Name();
     const char *p = s;
     while (*++s) {
        if (*s == '~') {
           if (Level--)
              p = s + 1;
           else
              break;
           }
        }
     title = MALLOC(char, s - p + 1);
     strn0cpy(title, p, s - p +1);
     name = strdup(title);
     }
  else {
     if (Level == level) { // recording entry
        string buffer;
        stringstream titlebuffer;
        stringstream idbuffer;
        // date and time of recording
        struct tm tm_r;
        time_t start = Recording->Start();
        struct tm *t=localtime_r(&start,&tm_r);
        // display symbol
        buffer = filename;
        if (Recording->IsPesRecording())
           buffer += "/001.vdr";
        else
           buffer += "/00001.ts";
        if (access(buffer.c_str(), R_OK)) {
           buffer = filename;
           buffer += "/dvd.vdr";
           isdvd =! access(buffer.c_str(), R_OK);
           buffer = filename;
           buffer += "/hdd.vdr";
           ishdd =! access(buffer.c_str(), R_OK);
           }
        if (MoveCutterThread->IsMoving(filename))
           titlebuffer << Icons::MovingRecording(); // moving recording
        else if (ishdd)
           titlebuffer << Icons::HDD(); // archive hdd
        else if (isdvd)
           titlebuffer << Icons::DVD(); // archive dvd
        else if(MoveCutterThread->IsCutting(filename))
           titlebuffer << Icons::Scissor(); // cutting recording
        else if(Recording->IsNew() && !mysetup.PatchNew)
           titlebuffer << '*';
        else if(!Recording->IsNew() && mysetup.PatchNew)
           titlebuffer << Icons::Continue(); // alternative to new marker / rewind / continue
        else titlebuffer << ' '; // no icon
        titlebuffer << '\t';
        // loop all columns and write each output to ostringstream
        for (int i = 0; i < MAX_RECLIST_COLUMNS; i++) {
           ostringstream sbuffer;
           if (mysetup.RecListColumn[i].Type == COLTYPE_DATE) {
              sbuffer << setw(2) << setfill('0') << t->tm_mday << '.'
                      << setw(2) << setfill('0') << t->tm_mon+1 << '.'
                      << setw(2) << setfill('0') << t->tm_year%100;
              }
           if (mysetup.RecListColumn[i].Type == COLTYPE_TIME) {
              sbuffer << setw(2) << setfill('0') << t->tm_hour << '.'
                      << setw(2) << setfill('0') << t->tm_min;
              }
           if (mysetup.RecListColumn[i].Type == COLTYPE_DATETIME) {
              sbuffer << setw(2) << setfill('0') << t->tm_mday << '.'
                      << setw(2) << setfill('0') << t->tm_mon+1 << '.'
                      << setw(2) << setfill('0') << t->tm_year%100;
              sbuffer << Icons::FixedBlank();
              sbuffer << setw(2) << setfill('0') << t->tm_hour << '.'
                      << setw(2) << setfill('0') << t->tm_min;
              }
           if (mysetup.RecListColumn[i].Type == COLTYPE_LENGTH) {
              buffer = filename;
              if (Recording->IsPesRecording())
                 buffer += "/index.vdr";
              else
                 buffer += "/index";
              struct stat statbuf;
              if (!stat(buffer.c_str(), &statbuf)) {
                 sbuffer << (int)(statbuf.st_size / 480 / Recording->FramesPerSecond()) << "'";
                 }
              else {
                 // get recording length from file 'length.vdr'
                 buffer = filename;
                 buffer += "/length.vdr";

                 ifstream in(buffer.c_str());
                 if (in) {
                    if (!in.eof())
                       getline(in,buffer);
                    sbuffer << buffer << "'";
                    in.close();
                    }
                 }
              }
           if (mysetup.RecListColumn[i].Type == COLTYPE_RATING) {
              // get recording rating from file 'rated.vdr'
              buffer = filename;
              buffer += "/rated.vdr";
              ifstream in(buffer.c_str());
              if (in) {
                 if (!in.eof())
                    getline(in,buffer);
                 int rated=atoi(buffer.c_str());
                 if (rated > 10)
                    rated = 10;
                 if (rated > 0) {
                    while (rated > 1) {
                       sbuffer << Icons::StarFull();
                       rated = rated - 2;
                       }
                    if (rated > 0) {
                       sbuffer << Icons::StarHalf();
                       rated--;
                       }
                    }
                    in.close();
                 }
              }
           if (mysetup.RecListColumn[i].Type == COLTYPE_FILE || mysetup.RecListColumn[i].Type == COLTYPE_FILETHENCOMMAND) {
              // get content from file
              buffer = filename;
              buffer += "/";
              buffer += mysetup.RecListColumn[i].Op1;
              ifstream in(buffer.c_str());
              if (in) {
                 if (!in.eof())
                    getline(in, buffer);
                 // cut to maximum width
                 buffer = buffer.substr(0, mysetup.RecListColumn[i].Width);
                 sbuffer << buffer;
                 in.close();
                 }
              else {
                 if (mysetup.RecListColumn[i].Type == COLTYPE_FILETHENCOMMAND) {
                    // execute the command given by Op2
                    char result [1024];
                    strcpy(result, mysetup.RecListColumn[i].Op2);
                    strcat(result, " \"");
                    strcat(result, filename);
                    strcat(result, "\"");
                    FILE *fp = popen(result, "r");
                    int read = fread(result, 1, sizeof(result), fp);
                    pclose (fp);
                    if (read > 0) {
                       // use output of command
                       // strip trailing whitespaces
                       result[read] = 0;
                       while (strlen(result) > 0 && (result[strlen(result) - 1] == 0x0a || result[strlen(result) - 1] == 0x0d || result[strlen(result) - 1] == ' ')) {
                          result[strlen(result) - 1] = 0;
                          }
                       result[mysetup.RecListColumn[i].Width] = 0;
                       sbuffer << result;
                       }
                    else {
                       // retry reading the file (useful when the execution of the command created the file)
                       buffer = filename;
                       buffer += "/";
                       buffer += mysetup.RecListColumn[i].Op1;
                       ifstream in(buffer.c_str());
                       if (in) {
                          if (!in.eof())
                             getline(in, buffer);
                          // cut to maximum width
                          buffer = buffer.substr(0, mysetup.RecListColumn[i].Width);
                          sbuffer << buffer;
                          in.close();
                          }
                       }
                    }
                 }
              }
           // adjust alignment
           int iLeftBlanks = 0;
           switch (mysetup.RecListColumn[i].Align) {
              case 1:
                 // center alignment
                 iLeftBlanks = (mysetup.RecListColumn[i].Width - strlen(sbuffer.str().c_str())) / 2; // sbuffer.width()) / 2;
                 break;
              case 2:
                 // right alignment
                 iLeftBlanks = (mysetup.RecListColumn[i].Width - strlen(sbuffer.str().c_str())); // sbuffer.width());
                 break;
              default:
                 // left alignment
                 break;
              }
           if (iLeftBlanks > 0) {
              for (int j = 0; j < iLeftBlanks; j++) {
                 titlebuffer << Icons::FixedBlank();
                 }
              }
           titlebuffer << sbuffer.str() << '\t';
           } // loop all columns
        // recording title
        string _s = Recording->Name();
        string::size_type i = _s.rfind('~');
        if (i != string::npos) {
           titlebuffer << _s.substr(i + 1,_s.length() - i);
           }
        else {
           titlebuffer << _s;
           }
        title = strdup(titlebuffer.str().c_str());
        }
     else {
        if (Level > level) // any other
           title = strdup("");
        }
     }
  level = savedlevel;
  SetText(title);
}

myMenuRecordingItem::~myMenuRecordingItem()
{
  free(title);
  free(name);
}

void myMenuRecordingItem::IncrementCounter(bool New)
{
  totalEntries++;
  if (New)
     newEntries++;

  ostringstream entries;
  entries << setw(mysetup.RecsPerDir + 1) << totalEntries;

  if (mysetup.ShowNewRecs) {
     SetText(cString::sprintf("%s\t%s\t(%d)\t\t\t%s",
                            GetDirIsMoving() ? Icons::MovingDirectory() : Icons::Directory(),
                            // replace leading spaces with fixed blank (right align)
                            myStrReplace(entries.str(), ' ', Icons::FixedBlank()).c_str(),
                            newEntries,
                            name));
     }
  else {
     SetText(cString::sprintf("%s\t%s\t\t\t\t%s",
                            GetDirIsMoving() ? Icons::MovingDirectory() : Icons::Directory(),
                            // replace leading spaces with fixed blank (right align)
                            myStrReplace(entries.str(), ' ', Icons::FixedBlank()).c_str(),
                            name));
     }
}

void myMenuRecordingItem::SetMenuItem(cSkinDisplayMenu *DisplayMenu, int Index, bool Current, bool Selectable)
{
  if (!DisplayMenu->SetItemRecording(recording, Index, Current, Selectable, level, totalEntries, newEntries))
    DisplayMenu->SetItem(Text(), Index, Current, Selectable);
}

// --- myMenuRecordings -------------------------------------------------------
#define MB_PER_MINUTE 25.75 // this is just an estimate! (taken over from VDR)

bool myMenuRecordings::wasdvd;
bool myMenuRecordings::washdd;
dev_t myMenuRecordings::fsid = 0;
time_t myMenuRecordings::lastDiskSpaceCheck = 0;
int myMenuRecordings::lastFreeMB = -1;
cString myMenuRecordings::path;
cString myMenuRecordings::fileName;

myMenuRecordings::myMenuRecordings(const char *Base, int Level, bool OpenSubMenus, const cRecordingFilter *Filter)
:cOsdMenu("")
{
  if (mysetup.SetRecordingCat){
     SetMenuCategory(mcRecording);
  }
  int c[MAX_RECLIST_COLUMNS],i=0;

  for (i=0; i<MAX_RECLIST_COLUMNS; i++) {
    c[i] = 1;
    if ((mysetup.RecListColumn[i].Type != COLTYPE_NONE) &&
        (mysetup.RecListColumn[i].Width > 0)) {
      c[i] = mysetup.RecListColumn[i].Width+1;
    }
  }

  // widen the first column if there isn't enough space for the number of recordings in a direcory
  if (c[0] < mysetup.RecsPerDir+1) {
    c[0] = mysetup.RecsPerDir+1;
  }
  // widen the second column if the number of new recordings should be displayed and
  // there isn't enough space for the number of new recordings in a direcory
  if (mysetup.ShowNewRecs && c[1] < mysetup.RecsPerDir+3) {
    c[1] = mysetup.RecsPerDir+3;
  }

  SetCols(2, c[0], c[1], c[2], c[3]);

  base = Base ? strdup(Base) : NULL;
  level = Level;
  filter = Filter;
  helpkeys = -1;
  editMenu = false;
  secondMenu = false;
  buttonRed = NULL;

#if VDRVERSNUM < 20301
  Recordings.StateChanged(recordingsstate);
#endif

  Display(); // this keeps the higher level menus from showing up briefly when pressing 'Back' during replay

  if (wasdvd && !cControl::Control()) {
    char *cmd = NULL;
    if (-1 != asprintf(&cmd, "dvdarchive.sh umount \"%s\"", *strescape(myReplayControl::LastReplayed(), "'\\\"$"))) {
      isyslog("[extrecmenu] calling %s to unmount dvd", cmd);
      int result = SystemExec(cmd);
      if (result) {
        result = result / 256;
        if (result == 1)
          Skins.Message(mtError, tr("Error while mounting DVD!"));
        }
      isyslog("[extrecmenu] dvdarchive.sh returns %d", result);
      free(cmd);
      }

    wasdvd = false;
    }
  if (washdd &&! cControl::Control()) {
    char *cmd=NULL;
    if (-1 != asprintf(&cmd, "hddarchive.sh umount \"%s\"", *strescape(myReplayControl::LastReplayed(), "'\\\"$"))) {
      isyslog("[extrecmenu] calling %s to unmount Archive-HDD", cmd);
      int result = SystemExec(cmd);
      if (result) {
        result = result / 256;
        if (result == 1)
          Skins.Message(mtError, tr("Error while mounting Archive-HDD!"));
        }
      isyslog("[extrecmenu] hddarchive.sh returns %d", result);
      free(cmd);
      }

    washdd = false;
    }

  Set();
  if (Current() < 0)
     SetCurrent(First());
  else if ((mysetup.GoLastReplayed || mysetup.ReturnToRec) && (myReplayControl::LastReplayed() || *path || *fileName)) {
    if (!*path || Level < strcountchr(path, FOLDERDELIMCHAR)) {
      if (Open(true))
	 return;
      }
  }
  mysetup.ReturnToRec = false;

  Display();
  SetHelpKeys();
}

myMenuRecordings::~myMenuRecordings()
{
/*  if (myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current())) {
     if (!ri->IsDirectory())
        SetRecording(ri->Recording()->FileName());
     } */
  free(base);
}

int myMenuRecordings::FreeMB()
{
  if (lastFreeMB <= 0 || (time(NULL) - lastDiskSpaceCheck) > DISKSPACECHEK) {
     int freediskspace = 0;
     dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
     if (mysetup.FileSystemFreeMB) {
        string path = cVideoDirectory::Name();
        path += "/";
        char *tmpbase = base ? ExchangeChars(strdup(base), true) : NULL;
        if (tmpbase)
           path += tmpbase;

        struct stat statdir;
        if (!stat(path.c_str(), &statdir)) {
           if (statdir.st_dev != fsid) {
              fsid = statdir.st_dev;
              struct statvfs fsstat;
              if (!statvfs(path.c_str(), &fsstat)) {
                 freediskspace = int((double)fsstat.f_bavail / (double)(1024.0 * 1024.0 / fsstat.f_bsize));
#if VDRVERSNUM >= 20301
                 LOCK_DELETEDRECORDINGS_READ
                 for (const cRecording *rec = DeletedRecordings->First(); rec; rec = DeletedRecordings->Next(rec)) {
#else
                 for (cRecording *rec = DeletedRecordings.First(); rec; rec = DeletedRecordings.Next(rec)) {
#endif
                    if (!stat(rec->FileName(), &statdir)) {
                       if (statdir.st_dev == fsid) {
                          int ds = DirSizeMB(rec->FileName());
                          if (ds > 0)
                             freediskspace += ds;
                          else
                             esyslog("[extrecmenu] DirSizeMB(%s) failed!", rec->FileName());
                          }
                       }
                    }
                 }
              else {
                 esyslog("[extrecmenu] error while getting filesystem size - statvfs (%s): %s", path.c_str(), strerror(errno));
                 freediskspace = 0;
                 }
              }
           else {
              freediskspace = lastFreeMB;
              }
           }
        else {
           esyslog("[extrecmenu] error while getting filesystem size - stat (%s): %s", path.c_str(), strerror(errno));
           freediskspace = 0;
           }
        free(tmpbase);
        }
     else {
        cVideoDirectory::VideoDiskSpace(&freediskspace);
        }
     lastFreeMB = freediskspace;
     lastDiskSpaceCheck = time(NULL);
     }
  return lastFreeMB;
}

void myMenuRecordings::Title()
{
  stringstream buffer;
  if (MoveCutterThread->IsMoveListEmpty())
    buffer << Icons::MovingRecording();

  if (MoveCutterThread->IsCutterQueueEmpty())
    buffer << Icons::Scissor();

  if (MoveCutterThread->IsMoveListEmpty() || MoveCutterThread->IsCutterQueueEmpty())
    buffer << ' ';

  if (base)
    buffer << base;
  else
    buffer << trVDR("Recordings");

//  if(mysetup.SetRecordingCat == 0){
    int freemb = FreeMB();
#if VDRVERSNUM >= 20301
    LOCK_RECORDINGS_READ
    double MBperMinute = Recordings->MBperMinute();
#else
    double MBperMinute = Recordings.MBperMinute();
#endif
    int minutes = int(double(freemb) / (MBperMinute > 0 ? MBperMinute : MB_PER_MINUTE));

    buffer << " ("
           << minutes/60 << ":"
           << setw(2) << setfill('0') << minutes%60 << " "
           << trVDR("free")
           << ")";
//  }

  SetTitle(buffer.str().c_str());
}

void myMenuRecordings::SetHelpKeys(void)
{
  buttonRed = NULL;
  if (!HasSubMenu()) {
    myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current());
    int newhelpkeys = 0;
    if (ri) {
      if (ri->IsDirectory()) {
        if (ri->GetDirIsMoving())
          newhelpkeys = 6;
        else
          newhelpkeys = 1;
        }
      else {
        newhelpkeys = 2;
        if (ri->Recording()) {
          if (mysetup.UseVDRsRecInfoMenu) {
            if (!ri->Recording()->Info()->Title()) {
              newhelpkeys = 4;
              if (MoveCutterThread->IsMoving(ri->Recording()->FileName()) || MoveCutterThread->IsCutting(ri->Recording()->FileName()))
                newhelpkeys = 5;
              }
            }
          if(MoveCutterThread->IsMoving(ri->Recording()->FileName()) || MoveCutterThread->IsCutting(ri->Recording()->FileName()))
            newhelpkeys = 3;
          }
        }
      if (newhelpkeys != helpkeys) {
         LOCK_DELETEDRECORDINGS_READ;
         if (newhelpkeys == 1)
	    buttonRed = DeletedRecordings->Count() ? tr("Button$Undelete") : RecordingDirCommands.Count() ? tr("Button$Commands") : tr("Button$Open");
         else if (newhelpkeys > 1 && newhelpkeys < 6)
            buttonRed = DeletedRecordings->Count() ? tr("Button$Undelete") : RecordingCommands.Count() ? tr("Button$Commands") : tr("Button$Play");
         else
            buttonRed = DeletedRecordings->Count() ? tr("Button$Undelete") : tr("Button$Open");

         switch (newhelpkeys) {
           case 0: SetHelp(NULL); break;
           case 1: SetHelp(buttonRed, NULL, tr("Button$Edit")); break;
           case 2: SetHelp(buttonRed, tr("Button$Rewind"), tr("Button$Edit"), tr("Button$Info")); break;
           case 3: SetHelp(buttonRed, tr("Button$Rewind"), tr("Button$Cancel"), tr("Button$Info")); break;
           case 4: SetHelp(buttonRed, tr("Button$Rewind"), tr("Button$Edit"), NULL); break;
           case 5: SetHelp(buttonRed, tr("Button$Rewind"), tr("Button$Cancel"), NULL); break;
           case 6: SetHelp(buttonRed, NULL, tr("Button$Cancel")); break;
           }
      }
      helpkeys = newhelpkeys;
    }
  }
}

// create the menu list
void myMenuRecordings::Set(bool Refresh)
{
  if (cRecordings::GetRecordingsRead(recordingsStateKey)) {
     recordingsStateKey.Remove();
     cRecordings *Recordings = cRecordings::GetRecordingsWrite(recordingsStateKey); // write access is necessary for sorting!
     const char *CurrentRecording = *fileName ? *fileName : myReplayControl::LastReplayed();
     myMenuRecordingItem *LastItem = NULL;
     fsid = 0;
     if (myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current()))
        CurrentRecording = ri->Recording()->FileName();
     int current = Current();
     Clear();
     GetRecordingsSortMode(DirectoryName());
     Recordings->Sort();
     for (const cRecording *Recording = (mysetup.DescendSorting == 0 ? Recordings->First() : Recordings->Last()); Recording; Recording = (mysetup.DescendSorting == 0 ? Recordings->Next(Recording) : Recordings->Prev(Recording))) {
        if ((!filter || filter->Filter(Recording)) && (!base || (strstr(Recording->Name(), base) == Recording->Name() && Recording->Name()[strlen(base)] == FOLDERDELIMCHAR))) {
           myMenuRecordingItem *Item = new myMenuRecordingItem(Recording, level);
           myMenuRecordingItem *LastDir = NULL;
           if (Item->IsDirectory()) {
              // Sorting may ignore non-alphanumeric characters, so we need to explicitly handle directories in case they only differ in such characters:
              for (myMenuRecordingItem *p = LastItem; p; p = dynamic_cast<myMenuRecordingItem *>(p->Prev())) {
                 if (p->Name() && strcmp(p->Name(), Item->Name()) == 0) {
                    LastDir = p;
                    break;
                    }
                 }
              }
           if (*Item->Text() && !LastDir) {
              Add(Item);
              LastItem = Item;
              if (Item->IsDirectory())
                 LastDir = Item;
              }
           else
              delete Item;
           if (LastItem || LastDir) {
              if (LastItem) {
                 if (!MoveCutterThread->IsMoving(Recording->FileName()))
                    LastItem->SetDirIsMoving(false);
                 }
              if (*path) {
                 if (strcmp(path, Recording->Folder()) == 0)
                    SetCurrent(LastDir ? LastDir : LastItem);
                 }
              else if (CurrentRecording && strcmp(CurrentRecording, Recording->FileName()) == 0) {
                 SetCurrent(LastDir ? LastDir : LastItem);
                 if (Item && !Item->IsDirectory() && (Item->IsDVD() || Item->IsHDD()) && !cControl::Control())
                    cReplayControl::ClearLastReplayed(cReplayControl::LastReplayed());
                 }
              }
           if (LastDir)
              LastDir->IncrementCounter(Recording->IsNew());
           }
        }
     if (Current() < 0)
        SetCurrent(Get(current)); // last resort, in case the recording was deleted
     dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
     SetMenuSortMode(RecordingsSortMode == rsmName ? msmName : msmTime);
     recordingsStateKey.Remove(false); // sorting doesn't count as a real modification
     ForceFreeMbUpdate();
     Title();
     if (Refresh) {
        dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
        Display();
        }
     }
}

// returns the corresponding recording to an item
cRecording *myMenuRecordings::GetRecording(myMenuRecordingItem *Item)
{
#if VDRVERSNUM >= 20301
  LOCK_RECORDINGS_READ
  cRecording *recording = (cRecording *)Recordings->GetByName(Item->FileName());
#else
  cRecording *recording = Recordings.GetByName(Item->FileName());
#endif
  if (!recording)
     Skins.Message(mtError, trVDR("Error while accessing recording!"));
  return recording;
}

void myMenuRecordings::SetPath(const char *Path)
{
  path = Path;
}

void myMenuRecordings::SetRecording(const char *FileName)
{
  fileName = FileName;
}

cString myMenuRecordings::DirectoryName(void)
{
  cString d(cVideoDirectory::Name());
  if (base) {
     char *s = ExchangeChars(strdup(base), true);
     d = AddDirectory(d, s);
     free(s);
     }
  return d;
}

// opens a subdirectory
bool myMenuRecordings::Open(bool OpenSubMenus)
{
  myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current());
  if (ri && ri->IsDirectory() && (!*path || strcountchr(path, FOLDERDELIMCHAR) > 0)) {
     const char *t = ri->Name();
     cString buffer;
     if (base) {
        buffer = cString::sprintf("%s%c%s", base, FOLDERDELIMCHAR, t);
        t = buffer;
        }
     AddSubMenu(new myMenuRecordings(t, level + 1, OpenSubMenus, filter));
     return true;
     }
  return false;
}

// plays a recording
eOSState myMenuRecordings::Play(void)
{
  cString msg;
  const char *name = NULL;

  char path[MaxFileName];

  myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current());
  if (ri) {
#ifdef USE_PINPLUGIN
    if (cStatus::MsgReplayProtected(GetRecording(ri), ri->Name(), base, ri->IsDirectory()) == true)
      return osContinue;
#endif
    if (ri->IsDirectory())
      Open();
    else {
      if (ri->Recording()) {
        if (ri->IsHDD()) {
          char hddnr[BUFSIZ];
          cString buffer;
          FILE *f;

          buffer = cString::sprintf("%s/hdd.vdr", ri->Recording()->FileName());
            if ((f = fopen(buffer, "r")) != NULL) {
              // get the hdd id
              if (fgets(hddnr, sizeof(hddnr), f)) {
                char *p = strchr(hddnr, '\n');
                if (p)
                  *p = 0;
                }
              fclose(f);
              }

            msg = cString::sprintf(tr("Please attach Archive-HDD %s"), hddnr);
            if (Interface->Confirm(msg)) {
              // recording is an archive hdd
              strcpy(path, ri->Recording()->FileName());
              name = strrchr(path, '/') + 1;
              msg = cString::sprintf("hddarchive.sh mount \"%s\" '%s'", *strescape(path, "'"), *strescape(name, "'\\\"$"));
              isyslog("[extrecmenu] calling %s to mount Archive-HDD", *msg);
              int result = SystemExec(msg);
              isyslog("[extrecmenu] hddarchive.sh returns %d", result);
              if (result) {
                result = result/256;
                if(result == 1)
                  Skins.Message(mtError, tr("Error while mounting Archive-HDD!"));
                if(result == 3)
                  Skins.Message(mtError, tr("Recording not found on Archive-HDD!"));
                if(result == 4)
                  Skins.Message(mtError, tr("Error while linking [0-9]*.vdr!"));
                if(result == 5)
                  Skins.Message(mtError, tr("sudo or mount --bind / umount error (vfat system)"));
                if(result == 127)
                  Skins.Message(mtError, tr("Script 'hddarchive.sh' not found!"));
                return osContinue;
                }
              washdd = true;
              }
            else {
              return osContinue;
              }
          }
        else if (ri->IsDVD()) {
          bool isvideodvd = false;
          char dvdnr[BUFSIZ];
	  cString buffer;
          FILE *f;

          buffer = cString::sprintf("%s/dvd.vdr", ri->Recording()->FileName());
          if ((f = fopen(buffer, "r")) != NULL) {
            // get the dvd id
            if (fgets(dvdnr, sizeof(dvdnr), f)) {
              char *p = strchr(dvdnr, '\n');
              if (p)
                *p = 0;
              }
            // determine if dvd is a video dvd
            char tmp[BUFSIZ];
            if (fgets(tmp, sizeof(dvdnr) ,f))
              isvideodvd = true;
            fclose(f);
            }

          msg = cString::sprintf(tr("Please insert DVD %s"), dvdnr);
          if (Interface->Confirm(msg)) {
            // recording is a video dvd
            if (isvideodvd) {
              cPlugin *plugin = cPluginManager::GetPlugin("dvd");
              if (plugin) {
                cOsdObject *osd=plugin->MainMenuAction();
                delete osd;
                osd = NULL;
                return osEnd;
                }
              else {
                Skins.Message(mtError, tr("DVD plugin is not installed!"));
                return osContinue;
                }
              }
            // recording is an archive dvd
            else {
              strcpy(path, ri->Recording()->FileName());
              name = strrchr(path, '/') + 1;
              msg = cString::sprintf("dvdarchive.sh mount \"%s\" '%s'", *strescape(path, "'"), *strescape(name, "'\\\"$"));
              isyslog("[extrecmenu] calling %s to mount dvd", *msg);
              int result = SystemExec(msg);
              isyslog("[extrecmenu] dvdarchive.sh returns %d", result);
              if (result) {
                result=result/256;
                if (result == 1)
                  Skins.Message(mtError, tr("Error while mounting DVD!"));
                if (result == 2)
                  Skins.Message(mtError, tr("No DVD in drive!"));
                if (result == 3)
                  Skins.Message(mtError, tr("Recording not found on DVD!"));
                if (result == 4)
                  Skins.Message(mtError, tr("Error while linking [0-9]*.vdr!"));
                if (result == 5)
                  Skins.Message(mtError, tr("sudo or mount --bind / umount error (vfat system)"));
                if (result == 127)
                  Skins.Message(mtError, tr("Script 'dvdarchive.sh' not found!"));
                return osContinue;
                }
              wasdvd = true;
              }
            }
          else {
            return osContinue;
            }
          }
        myReplayControl::SetRecording(ri->Recording()->FileName());
        cControl::Shutdown();
        isyslog("[extrecmenu] starting replay of recording");
        cControl::Launch(new myReplayControl());
        return osEnd;
        }
      }
    }
  return osContinue;
}

// plays a recording from the beginning
eOSState myMenuRecordings::Rewind(void)
{
  if (HasSubMenu() || Count() == 0)
    return osContinue;
  myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current());
  if (ri && !ri->IsDirectory()) {
    cDevice::PrimaryDevice()->StopReplay(); // must do this first to be able to rewind the currently replayed recording
    cResumeFile ResumeFile(ri->Recording()->FileName(), ri->Recording()->IsPesRecording());
    ResumeFile.Delete();
    return Play();
  }
  return osContinue;
}

// delete a recording
eOSState myMenuRecordings::Delete(void)
{
  editMenu = false;
  if (HasSubMenu() || Count()==0)
    return osContinue;
  myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current());
  if (ri && !ri->IsDirectory()) {
     if (Interface->Confirm(trVDR("Delete recording?"))) {
        if (cRecordControl *rc = cRecordControls::GetRecordControl(ri->Recording()->FileName())) {
           if (Interface->Confirm(trVDR("Timer still recording - really delete?"))) {
              if (cTimer *Timer = rc->Timer()) {
#if VDRVERSNUM >= 20301
                 LOCK_TIMERS_WRITE;
                 Timer->Skip();
                 cRecordControls::Process(Timers, time(NULL));
#else
                 Timer->Skip();
                 cRecordControls::Process(time(NULL));
#endif
                 if (Timer->IsSingleEvent()) {
#if VDRVERSNUM >= 20301
                    Timers->Del(Timer);
#else
                    Timers.Del(Timer);
#endif
                    isyslog("deleting timer %s", *Timer->ToDescr());
                    }
                 }
              }
           else
              return osContinue;
           }
        cString FileName;
        {
          LOCK_RECORDINGS_READ;
          if (const cRecording *Recording = Recordings->GetByName(ri->Recording()->FileName())) {
             FileName = Recording->FileName();
             if (RecordingsHandler.GetUsage(FileName)) {
                if (!Interface->Confirm(tr("Recording is being edited - really delete?")))
                   return osContinue;
                }
             }
        }
        RecordingsHandler.Del(FileName); // must do this w/o holding a lock, because the cleanup section in cDirCopier::Action() might request one!
        if (cReplayControl::NowReplaying() && strcmp(cReplayControl::NowReplaying(), FileName) == 0)
           cControl::Shutdown();
        cRecordings *Recordings = cRecordings::GetRecordingsWrite(recordingsStateKey);
        Recordings->SetExplicitModify();
        cRecording *Recording = Recordings->GetByName(FileName);
        if (!Recording || Recording->Delete()) {
           myReplayControl::ClearLastReplayed(FileName);
#if VDRVERSNUM >= 20301
           Recordings->DelByName(FileName);
#else
           Recordings.DelByName(FileName);
#endif
           cOsdMenu::Del(Current());
           SetHelpKeys();
           ForceFreeMbUpdate();
#if VDRVERSNUM >= 20301
           Recordings->SetModified();
           recordingsStateKey.Remove();
#endif
	   dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
           Display();
           dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
           if (!Count()) {
              dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
              return osBack;
	   }
           dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
           return osUser2;
           }
        else
           Skins.Message(mtError, trVDR("Error while deleting recording!"));
#if VDRVERSNUM >= 20301
        recordingsStateKey.Remove();
#endif
        dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
        }
     }
  SetHelpKeys();
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  return osContinue;
}

// renames a recording
eOSState myMenuRecordings::Rename(void)
{
  editMenu = false;
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  if (myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current())) {
     if (ri->IsDirectory())
        return AddSubMenu(new myMenuPathEdit(cString(ri->Recording()->Name(), strchrn(ri->Recording()->Name(), FOLDERDELIMCHAR, ri->Level() + 1)), false));
     else if (ri->Recording())
        return AddSubMenu(new myMenuRecordingEdit(ri->Recording(), 1));
  }
//  return osContinue;
  return osUser1;
}

// edit details of a recording
eOSState myMenuRecordings::Details(void)
{
  editMenu = false;
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  if (myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current())) {
     if (ri->Recording())
        return AddSubMenu(new myMenuRecordingEdit(ri->Recording(), 0));
     }
  return osContinue;
}

// moves a recording
eOSState myMenuRecordings::MoveRec(void)
{
  editMenu = false;
  if (HasSubMenu() || Count() == 0)
    return osContinue;
  if (myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current())) {
     myMenuMoveRecording::clearall = false;
     if (ri->IsDirectory())
        return AddSubMenu(new myMenuMoveRecording(NULL, base, ri->Name()));
     else 
        return AddSubMenu(new myMenuMoveRecording(ri->Recording(), NULL, NULL));
     }
  return osContinue;
}

// opens an info screen to a recording
eOSState myMenuRecordings::Info(void)
{
  if (HasSubMenu() || Count()==0)
    return osContinue;
  if (myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current())) {
     if (!ri->IsDirectory()) {
        if (mysetup.UseVDRsRecInfoMenu && (!ri->Recording() || (ri->Recording() && !ri->Recording()->Info()->Title())))
           return osContinue;
        else {
           return AddSubMenu(new myMenuRecording(ri->Recording(), true));
           }
	}
     }
  return osContinue;
}

// execute a command for a recording
eOSState myMenuRecordings::Commands(eKeys Key)
{
  if (HasSubMenu() || Count()==0)
    return osContinue;

  myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current());
  if (ri) {
     char *parameter = NULL;
     if (ri->IsDirectory()) {
        char *strBase = base ? ExchangeChars(strdup(base), true) : NULL;
        char *strName = ExchangeChars(strdup(ri->Name()), true);
        if (-1 == asprintf(&parameter, "\"%s/%s/%s\"", cVideoDirectory::Name(), strBase ? strBase : "", strName))
          parameter = NULL;
        free(strBase);
        free(strName);
        }
     else {
        if (-1 == asprintf(&parameter, "\"%s\"", ri->Recording()->FileName()))
          parameter=NULL;
        }
     myMenuCommands *menu;
     eOSState state = AddSubMenu(menu = new myMenuCommands(trVDR("Recording commands"), ri->IsDirectory() ? &RecordingDirCommands : &RecordingCommands, parameter ? parameter : ""));
     free(parameter);
     if (Key != kNone)
        state = menu->ProcessKey(Key);
     return state;
     }
  return osContinue;
}

eOSState myMenuRecordings::Sort(void)
{
  if (HasSubMenu())
     return osContinue;
  IncRecordingsSortMode(DirectoryName());
  recordingsStateKey.Reset();
  Set(true);
  return osContinue;
}

eOSState myMenuRecordings::Red(void)
{
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current());
  LOCK_DELETEDRECORDINGS_READ;
  if (DeletedRecordings->Count())
     return osContinue;
  else
//  secondMenu = true;
     helpkeys > 0 && ri && ((ri->IsDirectory() && RecordingDirCommands.Count()) || (!ri->IsDirectory() && RecordingCommands.Count()))) ? Commands() : Play();
//  SetHelp(tr("Button$Play"), tr("Button$Copy"), tr("Button$Undelete"), tr("Button$Info"));
  return osContinue;
}

eOSState myMenuRecordings::Yellow(void)
{
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current());
  editMenu = true;
  if (ri && ri->IsDirectory()) {
     if (ri->GetDirIsMoving()) {
        string path;
        if (base) {
           path = base;
           path += "~";
           path += ri->Name();
           }
        else
           path = ri->Name();
        if (Interface->Confirm(tr("Cancel moving?"))) {
#if VDRVERSNUM >= 20301
           LOCK_RECORDINGS_READ
           for (const cRecording *rec = Recordings->First(); rec; rec = Recordings->Next(rec))
#else
           for (cRecording *rec = Recordings.First(); rec; rec = Recordings.Next(rec))
#endif
           {
               if (!strncmp(path.c_str(), rec->Name(), path.length()))
                  MoveCutterThread->CancelMove(rec->FileName());
               }
           Set(true);
           }
        }
     else {
        SetHelp(tr("Button$Rename"), tr("Button$Move"), NULL, tr("Details"));
        }
     }
  else {
     cRecording *rec = GetRecording(ri);
     if (rec) {
#ifdef USE_PINPLUGIN
        if (cStatus::MsgReplayProtected(rec, item->Name(), base, item->IsDirectory()) == true)
           break;
#endif
        if (MoveCutterThread->IsCutting(rec->FileName())) {
           if (Interface->Confirm(trVDR("Cancel editing?"))) {
              MoveCutterThread->CancelCut(rec->FileName());
              Set(true);
              }
           }
        else if (MoveCutterThread->IsMoving(rec->FileName())) {
           if (Interface->Confirm(tr("Cancel moving?"))) {
              MoveCutterThread->CancelMove(rec->FileName());
              Set(true);
              }
           }
        else {
           SetHelp(tr("Button$Rename"), tr("Button$Move"), tr("Button$Delete"), !ri->IsDVD() && !ri->IsHDD() ? tr("Details") : NULL);
           }
        }
     }
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  return osContinue;
}

eOSState myMenuRecordings::ProcessKey(eKeys Key)
{
  bool HadSubMenu = HasSubMenu();
  eOSState state = cOsdMenu::ProcessKey(Key);

  if (!(state == osUnknown) || (state == osContinue))
     dsyslog ("%s %s %d state = %i\n", __FILE__, __func__,  __LINE__, state);

  dsyslog ("%s %s %d Key = %i\n", __FILE__, __func__,  __LINE__, Key);

  if (state == osUnknown || state == osBack) {
     myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current());

     if (editMenu || secondMenu) {
        dsyslog ("%s %s %d Edit\n", __FILE__, __func__,  __LINE__);
        if (Key == kRed || Key == kGreen || Key == kYellow || (!ri->IsDVD() && !ri->IsHDD() && Key == kBlue) || Key == kBack) {
           helpkeys = -1;
           if (editMenu)
              dsyslog ("%s %s %d Edit\n", __FILE__, __func__,  __LINE__);
           else
              dsyslog ("%s %s %d Second\n", __FILE__, __func__,  __LINE__);
           }
        }

     switch(Key) {
       case kPlayPause:
       case kPlay:
       case kOk:     if (editMenu)
                        break;
                     else
                        return Play();
       case kRed:    if (editMenu)
                        return Rename();
                     else
                        return Red(); //(helpkeys > 0 && ri && ((ri->IsDirectory() && RecordingDirCommands.Count()) || (!ri->IsDirectory() && RecordingCommands.Count()))) ? Commands() : Play();
       case kGreen:  if (editMenu)
                        return MoveRec();
                     else
                        return Rewind();
       case kYellow: if (editMenu)
                        return Delete();
                     else
                        return Yellow();
       case kInfo:   return Info();
       case kBlue:   if (editMenu)
                        if (ri && !ri->IsDVD() && !ri->IsHDD())
                           return Details();
                        else
                           break;
                     else
                        return Info();
       case k1...k9: if (editMenu)
                        break;
                     else
                        return Commands(Key);
       case k0:      return Sort();
       case kBack:   if (editMenu || secondMenu) {
                        secondMenu = false;
                        editMenu = false;
                        SetHelpKeys();
                        return osContinue;
                        }
       default: break;
       }
     }
  else if (state == osUser1) {
     dsyslog ("%s %s %d osUser1\n", __FILE__, __func__,  __LINE__);
     // a recording or path was renamed, so let's refresh the menu
     CloseSubMenu(false);
     if (base)
        return state; // closes all recording menus except for the top one
     Set(); // this is the top level menu, so we refresh it...
     Open(true); // ...and open any necessary submenus to show the new name
     if (!HasSubMenu()) {
        LOCK_RECORDINGS_READ;
        Display();
        }
     path = NULL;
     fileName = NULL;
     }
  else if (state == osUser2) {
     dsyslog ("%s %s %d osUser2\n", __FILE__, __func__,  __LINE__);
     // a recording in a sub folder was deleted, so update the current item
     cOsdMenu *m = HasSubMenu() ? SubMenu() : this;
     if (myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current())) {
        if (myMenuRecordingItem *riSub = (myMenuRecordingItem *)m->Get(m->Current()))
           ri->SetRecording(riSub->Recording());
        }
     Set();
     }
  if (!HasSubMenu()) {
     if (HadSubMenu) {
        dsyslog ("%s %s %d Key = %i\n", __FILE__, __func__,  __LINE__, Key);
        if (Key == kYellow || state == osUser3) {
           dsyslog ("%s %s %d kYellow\n", __FILE__, __func__,  __LINE__);
           // the last recording in a subdirectory was deleted, so let's go back up
           cOsdMenu::Del(Current());
           if (!Count())
              return osBack;
           }
        }
     if (MoveCutterThread->IsCutterQueueEmpty() || MoveCutterThread->IsMoveListEmpty()) {
        LOCK_RECORDINGS_WRITE; // to trigger a state change
        Recordings->TouchUpdate();
        }
     Set(true);
#if VDRVERSNUM >= 20301
    if (Key != kNone)
#else
    if ((!HasSubMenu() && Key != kNone) || stateChanged)
#endif
      SetHelpKeys();
  }
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  return state;
}
