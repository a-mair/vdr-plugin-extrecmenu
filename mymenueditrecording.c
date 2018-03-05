/*
 * See the README file for copyright information and how to reach the author.
 */

#include <sys/statvfs.h>
#include <string>
#include <vdr/videodir.h>
#include <vdr/remote.h>
#include <vdr/menu.h>
#include <vdr/interface.h>
#include "mymenurecordings.h"
#include "tools.h"

using namespace std;

// --- myMenuNewName ----------------------------------------------------------
bool myMenuMoveRecording::clearall = false;
char newname[128]; //TODO

class myMenuNewName:public cOsdMenu
{
private:
  char name[128];
public:
  myMenuNewName();
  virtual eOSState ProcessKey(eKeys Key);
};

myMenuNewName::myMenuNewName()
:cOsdMenu(tr("New folder"), 12)
{
  strn0cpy(name, tr("New folder"), sizeof(name));
  Add(new cMenuEditStrItem(trVDR("Name"), name, sizeof(name), trVDR(FileNameChars)));
  cRemote::Put(kRight);
}

eOSState myMenuNewName::ProcessKey(eKeys Key)
{
  eOSState state = cOsdMenu::ProcessKey(Key);
  if (state == osContinue) {
     if (Key == kOk) {
        if (strchr(name, '.') == name || !strlen(name)) {
           Skins.Message(mtError, tr("Invalid filename!"));
           cRemote::Put(kRight);
           state = osContinue;
           }
        else {
           strn0cpy(newname, name, sizeof(newname));
           state = osBack;
           }
        }
     if (Key == kBack)
        state = osBack;
     }
  return state;
}

// --- myMenuMoveRecordingItem ------------------------------------------------
class myMenuMoveRecordingItem : public cOsdItem
{
private:
  int level;
  char *title;
public:
  myMenuMoveRecordingItem(const char *Title, int Level);
#if VDRVERSNUM >= 20301
  myMenuMoveRecordingItem(const cRecording *Recording, int Level);
#else
  myMenuMoveRecordingItem(cRecording *Recording, int Level);
#endif
  int Level() {return level;}
  void SetLevel(int Level) {level = Level;}
};

myMenuMoveRecordingItem::myMenuMoveRecordingItem(const char *Title, int Level)
{
  level = Level;
  title = strdup(Title);
  SetText(title);
}

#if VDRVERSNUM >= 20301
myMenuMoveRecordingItem::myMenuMoveRecordingItem(const cRecording *Recording, int Level)
#else
myMenuMoveRecordingItem::myMenuMoveRecordingItem(cRecording *Recording, int Level)
#endif
{
  level = 0;
  const char *s = Recording->Name();
  while (*++s) {
     if (*s == '~')
        level++;
     }
  if (Level < level) {
     s = Recording->Name();
     const char *p = s;
     while (*++s) {
        if (*s == '~') {
           if (Level--)
              p = s+1;
           else
              break;
           }
        }
     title = MALLOC(char, s-p+1);
     strn0cpy(title, p, s-p+1);
     SetText(title);
     }
  else
     SetText("");
}

// --- myMenuMoveRecording ----------------------------------------------------
myMenuMoveRecording::myMenuMoveRecording(const cRecording *Recording, const char *DirBase, const char *DirName, const char *Base, int Level)
:cOsdMenu(Base ? Base : "")
{
 dirbase = DirBase ? strdup(DirBase) : NULL;
 dirname = DirName ? strdup(DirName) : NULL;
 strn0cpy(newname, "", sizeof(newname));
 recording = Recording;
 base = Base ? strdup(Base) : NULL;
 level = Level;
 Set();
 SetHelp(tr("Button$Cancel"), NULL, tr("Button$Create"), tr("Button$Move"));
}

myMenuMoveRecording::~myMenuMoveRecording()
{
 free(base);
 free(dirbase);
 free(dirname);
}

void myMenuMoveRecording::Set()
{
  if (level == 0)
    Add(new myMenuMoveRecordingItem(tr("[base dir]"), 0));
#if VDRVERSNUM >= 20301
  LOCK_RECORDINGS_WRITE
  Recordings->Sort();
#else
  cThreadLock RecordingsLock(&Recordings);
  Recordings.Sort();
#endif
  char *lastitemtext = NULL;
  myMenuMoveRecordingItem *lastitem = NULL;
#if VDRVERSNUM >= 20301
  for (const cRecording *_recording = Recordings->First(); _recording; _recording = Recordings->Next(_recording))
#else
  for (cRecording *_recording = Recordings.First(); _recording; _recording = Recordings.Next(_recording))
#endif
  {
     if (!base || (strstr(_recording->Name(), base) == _recording->Name() && _recording->Name() [strlen(base)] == '~')) {
        myMenuMoveRecordingItem *item = new myMenuMoveRecordingItem(_recording, level);
        if (*item->Text()) {
           if (lastitemtext && !strcmp(lastitemtext, item->Text())) { // same text
              if (lastitem && lastitem->Level() < item->Level()) // if level of the previous item is lower, set it to the new value
                 lastitem->SetLevel(item->Level());
              delete item;
              }
           else {
              Add (item); // different text means a new item to add
              lastitem = item;
              free(lastitemtext);
              lastitemtext = strdup(lastitem->Text());
              }
           }
        else
           delete item;
        }
     }
  free(lastitemtext);
}

eOSState myMenuMoveRecording::Open()
{
  myMenuMoveRecordingItem *item = (myMenuMoveRecordingItem*)Get(Current());
  if (item) {
     if (item->Level() > level) {
        const char *t = item->Text();
        char buffer[MaxFileName];
        if (base) {
           snprintf(buffer, sizeof(buffer), "%s~%s", base, t);
           t = buffer;
           }
        return AddSubMenu(new myMenuMoveRecording(recording, dirbase, dirname, t, level+1));
        }
     }
  return osContinue;
}

eOSState myMenuMoveRecording::MoveRec()
{
  char *oldname = NULL;
  char *newname = NULL;
  char *dir = NULL;
  char *tmpdirbase = dirbase ? ExchangeChars(strdup(dirbase), true) : NULL;
  char *tmpdirname = dirname ? ExchangeChars(strdup(dirname), true) : NULL;

  eOSState state = osContinue;

  if (dirname) {
     if (-1 == asprintf(&oldname, "%s%s%s/%s", cVideoDirectory::Name(), dirbase ? "/" : "", tmpdirbase ? tmpdirbase : "", tmpdirname))
        oldname = NULL;
     }
  else
     oldname = strdup(recording->FileName());

  if (oldname) {
    if (myMenuMoveRecordingItem *item = (myMenuMoveRecordingItem*)Get(Current())) {
       if (strcmp(tr("[base dir]"), item->Text())) {
          if (dirname) {
             if (-1 == asprintf(&dir, "%s%s%s", base ? base : "", base ? "~": "", item->Text()))
                dir = NULL;
             }
          else {  // needed for move recording menu
             const char *p = strrchr(recording->Name(), '~');
             if (-1 == asprintf(&dir, "%s%s%s~%s", base ? base : "", base ? "~" : "", item->Text(), p ? p+1 : recording->Name()))
                dir=NULL;
             }
          }
       else {
          if (!dirname) {
             const char * p = strrchr(recording->Name(), '~');
             if (-1 == asprintf(&dir, "%s", p ? ++p : recording->Name()))
                dir = NULL;
             }
          }
       }
    else {
       if (dirname) {
          if (-1 == asprintf(&dir, "%s", base))
             dir = NULL;
          }
       else {
          const char *p = strrchr(recording->Name(), '~');
          if (-1 == asprintf(&dir, "%s~%s", base, p ? p : recording->Name()))
             dir = NULL;
          }
       }
    if (dir)
       dir = ExchangeChars(dir, true);
    if (-1 == asprintf(&newname, "%s%s%s%s", cVideoDirectory::Name(), dir?"/":"", dir ? dir : "", strrchr(dirname ? oldname : recording->FileName(), '/')))
       newname = NULL;
    if (newname) {
       // getting existing part of target path
       string path = newname;
       string::size_type pos = string::npos;
       do
          pos = path.rfind('/', pos)-1;
       while (access(path.substr(0, pos+1).c_str(), R_OK));
       path = path.substr(0, pos+1);
       struct stat stat1, stat2;
       stat(oldname, &stat1);
       stat(path.c_str(), &stat2);
       // are source and target at the same filesystem?
       if (stat1.st_dev == stat2.st_dev) {
          if (MoveRename(oldname, newname, dirname ? NULL : recording, true)) {
             clearall = true;
             state = osBack;
             }
          }
       else {
          struct statvfs fsstat;
          if (!statvfs(path.c_str(), &fsstat)) {
             int freemb = int((double)fsstat.f_bavail / (1024.0 * 1024.0 / fsstat.f_bsize));
             int recmb = 0;
             // moving a single recording
             if (recording) {
                recmb = DirSizeMB(recording->FileName());
                if (freemb-recmb > 0  || Interface->Confirm(tr("Target filesystem filled - try anyway?"))) {
                   dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
                   if (!MoveCutterThread)
                      MoveCutterThread = new WorkerThread();
                   MoveCutterThread->AddToMoveList(oldname, newname);
                   dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
                   clearall = true;
                   state = osBack;
                   }
                }
             // moving a directory
             else {
                string buf = oldname;
                buf += "/";
                if (!buf.compare(0, buf.length(), newname))
                   Skins.Message(mtError,tr("Moving into own sub-directory not allowed!"));
                else {
#if VDRVERSNUM >= 20301
                   LOCK_RECORDINGS_READ
                   for (const cRecording *rec = Recordings->First(); rec; rec = Recordings->Next(rec))
#else
                   cThreadLock RecordingsLock(&Recordings);
                   for (cRecording *rec = Recordings.First(); rec; rec = Recordings.Next(rec))
#endif
                   {
                      if (!strncmp(oldname, rec->FileName(), strlen(oldname)))
                         recmb += DirSizeMB(rec->FileName());
                      }

                   if (freemb-recmb > 0  || Interface->Confirm(tr("Target filesystem filled - try anyway?"))) {
#if VDRVERSNUM >= 20301
                      for (const cRecording *rec = Recordings->First(); rec; rec = Recordings->Next(rec))
#else
                      for (cRecording *rec = Recordings.First(); rec; rec = Recordings.Next(rec))
#endif
                      {
                         if (!strncmp(oldname, rec->FileName(), strlen(oldname))) {
                            char *_buf = ExchangeChars(strdup(oldname+strlen(cVideoDirectory::Name()) + 1), false);
                            if (strcmp(rec->Name(), _buf)) {
                               free(_buf);
                               if (-1 == asprintf(&_buf, "%s%s", newname, rec->FileName()+strlen(oldname)))
                                  _buf = NULL;
                               if (_buf) {
                                  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
                                  if (!MoveCutterThread)
                                     MoveCutterThread = new WorkerThread();
                                  MoveCutterThread->AddToMoveList(rec->FileName(), _buf);
                                  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
                                  }
                               }
                            free(_buf);
                            _buf = NULL;
                            }
                         }
                      clearall = true;
                      state = osBack;
                      }
                   }
                }
             }
          else {
             Skins.Message(mtError, tr("Can't get filesystem information"));
             esyslog("[extrecmenu] %s", strerror(errno));
             }
          }
       free(newname);
       }
    free(oldname);
    }
  free(dir);
  free(tmpdirbase);
  free(tmpdirname);
  return state;
}

eOSState myMenuMoveRecording::Create()
{
  return AddSubMenu(new myMenuNewName);
}

eOSState myMenuMoveRecording::ProcessKey(eKeys Key)
{
  eOSState state=cOsdMenu::ProcessKey(Key);
  if (state == osUnknown) {
     switch(Key) {
        case kRed: clearall = true; break;
        case kYellow: return Create();
        case kBlue: return MoveRec();
        case kOk: return Open();
        default: break;
        }
     }
  if (newname[0] != 0) {
     Add(new myMenuMoveRecordingItem(newname, level + 2));
     Display();
     strn0cpy(newname, "", sizeof(newname));
     }
  if (clearall)
     return osBack;
  return state;
}

// --- myMenuPathEdit ---------------------------------------------------------

myMenuPathEdit::myMenuPathEdit(const char *Path, bool WhatTodoPath)
:cOsdMenu(tr("Edit path"), 12)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  SetMenuCategory(mcRecordingEdit);
  path = Path;
  *folder = 0;
  *name = 0;
  whatTodoPath = WhatTodoPath;
  const char *s = strrchr(path, FOLDERDELIMCHAR);
  if (s) {
     strn0cpy(folder, cString(path, s), sizeof(folder));
     s++;
     }
  else
     s = path;
  strn0cpy(name, s, sizeof(name));
  {
    LOCK_RECORDINGS_READ;
    pathIsInUse = Recordings->PathIsInUse(path);
  }
  dsyslog ("%s %s %d whatTodoPath = %i\n", __FILE__, __func__,  __LINE__, whatTodoPath);
  cOsdItem *p;
  if (whatTodoPath) {
     Add(p = folderItem = new cMenuEditStrItem(tr("Folder"), folder, sizeof(folder)));
     p->SetSelectable(!pathIsInUse);
     }
  else {
     Add(p = new cMenuEditStrItem(tr("Name"), name, sizeof(name)));
     p->SetSelectable(!pathIsInUse);
     }
  if (pathIsInUse) {
     Add(new cOsdItem("", osUnknown, false));
     Add(new cOsdItem(tr("This folder is currently in use - no changes are possible!"), osUnknown, false));
     }
  Display();
  if ((!pathIsInUse) && (whatTodoPath))
     SetHelp(tr("Button$Folder"));
}

eOSState myMenuPathEdit::SetFolder(void)
{
  if (cMenuFolder *mf = dynamic_cast<cMenuFolder *>(SubMenu())) {
     strn0cpy(folder, mf->GetFolder(), sizeof(folder));
     SetCurrent(folderItem);
     Display();
     }
  return CloseSubMenu();
}

eOSState myMenuPathEdit::Folder(void)
{
  return AddSubMenu(new cMenuFolder(tr("Select folder"), &Folders, path));
}

eOSState myMenuPathEdit::ApplyChanges(void)
{
  if (!*name) {
     *name = ' '; // name must not be empty!
     name[1] = 0;
     }
  cString NewPath = *folder ? cString::sprintf("%s%c%s", folder, FOLDERDELIMCHAR, name) : name;
  NewPath.CompactChars(FOLDERDELIMCHAR);
  if (strcmp(NewPath, path)) {
     LOCK_RECORDINGS_WRITE;
     Recordings->SetExplicitModify();
     int NumRecordings = Recordings->GetNumRecordingsInPath(path);
     if (NumRecordings > 1 && !Interface->Confirm(cString::sprintf(tr("Move entire folder containing %d recordings?"), NumRecordings)))
        return osContinue;
     if (!Recordings->MoveRecordings(path, NewPath)) {
        Skins.Message(mtError, tr("Error while moving folder!"));
        return osContinue;
        }
     myMenuRecordings::SetPath(NewPath); // makes sure the Recordings menu will reposition to the new path
     Recordings->SetModified();
     return osUser1;
     }
  return osBack;
}

eOSState myMenuPathEdit::ProcessKey(eKeys Key)
{
  eOSState state = cOsdMenu::ProcessKey(Key);
  if (state == osUnknown) {
     if (!pathIsInUse) {
        switch (Key) {
		case kRed: return whatTodoPath ? Folder() : osContinue;
          case kOk:  return ApplyChanges();
          default: break;
          }
        }
     else if (Key == kOk)
        return osBack;
     }
  else if (state == osEnd && HasSubMenu())
     state = SetFolder();
  return state;
}

// --- myMenuRecordingEdit ----------------------------------------------------

myMenuRecordingEdit::myMenuRecordingEdit(const cRecording *Recording, int WhatTodoRec)
:cOsdMenu(tr("Edit recording"), 12)
{
  SetMenuCategory(mcRecordingEdit);
  recording = Recording;
  originalFileName = recording->FileName();
  strn0cpy(folder, recording->Folder(), sizeof(folder));
  strn0cpy(name, recording->BaseName(), sizeof(name));
  priority = recording->Priority();
  lifetime = recording->Lifetime();
  whatTodoRec = WhatTodoRec;
  folderItem = NULL;
  nameItem = NULL;
  buttonFolder = NULL;
  buttonAction = NULL;
  buttonDeleteMarks = NULL;
  actionCancel = NULL;
  doCut = NULL;
  recordingIsInUse = ruNone;
  Set();
}

void myMenuRecordingEdit::Set(void)
{
  int current = Current();
  Clear();
  dsyslog ("%s %s %d whatTodoRec = %i\n", __FILE__, __func__,  __LINE__, whatTodoRec);
  recordingIsInUse = recording->IsInUse();
  cOsdItem *p;
  if (whatTodoRec == 2) {
     Add(p = folderItem = new cMenuEditStrItem(tr("Folder"), folder, sizeof(folder)));
     p->SetSelectable(!recordingIsInUse);
     }
  else if (whatTodoRec == 1) {
     Add(p = nameItem = new cMenuEditStrItem(tr("Name"), name, sizeof(name)));
     p->SetSelectable(!recordingIsInUse);
     }
  else {
     Add(p = new cMenuEditIntItem(tr("Priority"), &priority, 0, MAXPRIORITY));
     p->SetSelectable(!recordingIsInUse);
     Add(p = new cMenuEditIntItem(tr("Lifetime"), &lifetime, 0, MAXLIFETIME));
     p->SetSelectable(!recordingIsInUse);
     }
  if (recordingIsInUse) {
     Add(new cOsdItem("", osUnknown, false));
     Add(new cOsdItem(tr("This recording is currently in use - no changes are possible!"), osUnknown, false));
     }
  SetCurrent(Get(current));
  Display();
  SetHelpKeys();
}

void myMenuRecordingEdit::SetHelpKeys(void)
{
  buttonFolder = (!recordingIsInUse && (whatTodoRec == 2)) ? tr("Button$Folder") : NULL;
  buttonAction = NULL;
  buttonDeleteMarks = NULL;
  actionCancel = NULL;
  doCut = NULL;
  if ((recordingIsInUse & ruCut) != 0)
     buttonAction = actionCancel = ((recordingIsInUse & ruPending) != 0) ? tr("Button$Cancel cutting") : tr("Button$Stop cutting");
  else if ((recordingIsInUse & ruMove) != 0)
     buttonAction = actionCancel = ((recordingIsInUse & ruPending) != 0) ? tr("Button$Cancel moving") : tr("Button$Stop moving");
  else if ((recordingIsInUse & ruCopy) != 0)
     buttonAction = actionCancel = ((recordingIsInUse & ruPending) != 0) ? tr("Button$Cancel copying") : tr("Button$Stop copying");
  else if (recording->HasMarks()) {
     buttonAction = doCut = tr("Button$Cut");
     buttonDeleteMarks = tr("Button$Delete marks");
     }
  SetHelp(buttonFolder, buttonAction, buttonDeleteMarks);
}

bool myMenuRecordingEdit::RefreshRecording(void)
{
  if (const cRecordings *Recordings = cRecordings::GetRecordingsRead(recordingsStateKey)) {
     if ((recording = Recordings->GetByName(originalFileName)) != NULL)
        Set();
     else {
        recordingsStateKey.Remove();
        Skins.Message(mtWarning, tr("Recording vanished!"));
        return false;
        }
     recordingsStateKey.Remove();
     }
  return true;
}

eOSState myMenuRecordingEdit::SetFolder(void)
{
  if (cMenuFolder *mf = dynamic_cast<cMenuFolder *>(SubMenu())) {
     strn0cpy(folder, mf->GetFolder(), sizeof(folder));
     SetCurrent(folderItem);
     Display();
     }
  return CloseSubMenu();
}

eOSState myMenuRecordingEdit::Folder(void)
{
  return AddSubMenu(new cMenuFolder(tr("Select folder"), &Folders, recording->Name()));
}

eOSState myMenuRecordingEdit::Action(void)
{
  if (actionCancel)
     RecordingsHandler.Del(recording->FileName());
#if 0
  else if (doCut) {
     if (access(cCutter::EditedFileName(recording->FileName()), F_OK) != 0 || Interface->Confirm(tr("Edited version already exists - overwrite?"))) {
        if (!RecordingsHandler.Add(ruCut, recording->FileName()))
           Skins.Message(mtError, tr("Error while queueing recording for cutting!"));
        }
     }
#endif
  recordingIsInUse = recording->IsInUse();
  RefreshRecording();
  SetHelpKeys();
  return osContinue;
}

eOSState myMenuRecordingEdit::RemoveName(void)
{
  if (Get(Current()) == nameItem) {
     if (Interface->Confirm(tr("Rename recording to folder name?"))) {
        char *s = strrchr(folder, FOLDERDELIMCHAR);
        if (s)
           *s++ = 0;
        else
           s = folder;
        strn0cpy(name, s, sizeof(name));
        if (s == folder)
           *s = 0;
        Set();
        }
     }
  return osContinue;
}

eOSState myMenuRecordingEdit::DeleteMarks(void)
{
  if (buttonDeleteMarks && Interface->Confirm(tr("Delete editing marks for this recording?"))) {
     if (cMarks::DeleteMarksFile(recording))
        SetHelpKeys();
     else
        Skins.Message(mtError, tr("Error while deleting editing marks!"));
     }
  return osContinue;
}

eOSState myMenuRecordingEdit::ApplyChanges(void)
{
  cStateKey StateKey;
  cRecordings *Recordings = cRecordings::GetRecordingsWrite(StateKey);
  cRecording *Recording = Recordings->GetByName(recording->FileName());
  if (!Recording) {
     StateKey.Remove(false);
     Skins.Message(mtWarning, tr("Recording vanished!"));
     return osBack;
     }
  bool Modified = false;
  if (priority != recording->Priority() || lifetime != recording->Lifetime()) {
     if (!Recording->ChangePriorityLifetime(priority, lifetime)) {
        StateKey.Remove(Modified);
        Skins.Message(mtError, tr("Error while changing priority/lifetime!"));
        return osContinue;
        }
     Modified = true;
     }
  if (!*name) {
     *name = ' '; // name must not be empty!
     name[1] = 0;
     }
  cString NewName = *folder ? cString::sprintf("%s%c%s", folder, FOLDERDELIMCHAR, name) : name;
  NewName.CompactChars(FOLDERDELIMCHAR);
  if (strcmp(NewName, Recording->Name())) {
     if (!Recording->ChangeName(NewName)) {
        StateKey.Remove(Modified);
        Skins.Message(mtError, tr("Error while changing folder/name!"));
        return osContinue;
        }
     Modified = true;
     }
  if (Modified) {
     myMenuRecordings::SetRecording(Recording->FileName()); // makes sure the Recordings menu will reposition to the renamed recording
     Recordings->TouchUpdate();
     StateKey.Remove(Modified);
     return osUser1;
     }
  StateKey.Remove(Modified);
  return osBack;
}

eOSState myMenuRecordingEdit::ProcessKey(eKeys Key)
{
  if (!HasSubMenu()) {
     if (!RefreshRecording())
        return osBack; // the recording has vanished, so close this menu
     }
  eOSState state = cOsdMenu::ProcessKey(Key);
  if (state == osUnknown) {
     switch (Key) {
       case k0:      return RemoveName();
       case kRed:    return buttonFolder ? Folder() : osContinue;
       case kGreen:  return buttonAction ? Action() : osContinue;
       case kYellow: return buttonDeleteMarks ? DeleteMarks() : osContinue;
       case kOk:     return !recordingIsInUse ? ApplyChanges() : osBack;
       default: break;
       }
     }
  else if (state == osEnd && HasSubMenu())
     state = SetFolder();
  return state;
}
