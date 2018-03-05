/*
 * See the README file for copyright information and how to reach the author.
 */

#include <sys/statvfs.h>
#include <string>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <typeinfo>
#include <vdr/interface.h>
#include <vdr/videodir.h>
#include <vdr/status.h>
#include <vdr/osdbase.h>
#include <vdr/plugin.h>
#include <vdr/cutter.h>
#include <vdr/menu.h>
#include <vdr/menuitems.h>
#include <vdr/recording.h>
#include "myreplaycontrol.h"
#include "mymenurecordings.h"
#include "mymenusetup.h"
#include "tools.h"

#define DISKSPACECHEK     5 // seconds between disk space checks
#define RECEXT       ".rec"
#define DELEXT       ".del"

#define osUserRecRenamed osUser1
#define osUserRecMoved   osUser2
#define osUserRecRemoved osUser3
#define osUserRecEmpty   osUser4
#define osUserRecCopied  osUser5

int Ebene = 0;

using namespace std;

static bool UndeleteRecording(const cRecording *Recording)
{
  bool result = true;
  cString NewName = Recording->FileName();
  char *ext = (char *)strrchr(NewName, '.');
  if (strcmp(ext, DELEXT) == 0) {
     strncpy(ext, RECEXT, strlen(ext));
     while (access(NewName, F_OK) == 0) {
       // the new name already exists
       cString p = cVideoDirectory::PrefixVideoFileName(NewName, '!');
       if (*p)
         NewName = p;
     }
     isyslog("restoring deleted recording %s", Recording->FileName());
     if (access(Recording->FileName(), F_OK) == 0) {
        result = cVideoDirectory::RenameVideoFile(Recording->FileName(), NewName);
        if (result) {
           LOCK_RECORDINGS_WRITE;
           Recordings->AddByName(NewName);
           }
        }
     else {
        isyslog("deleted recording '%s' vanished", Recording->FileName());
        result = false;
        }
     }
  return result;
}

// --- myMenuFolderItem ------------------------------------------------------

class myMenuFolderItem : public cOsdItem {
private:
  cNestedItem *folder;
public:
  virtual void Set(void);
  myMenuFolderItem(cNestedItem *Folder);
  cNestedItem *Folder(void) { return folder; }
  };

myMenuFolderItem::myMenuFolderItem(cNestedItem *Folder)
:cOsdItem(Folder->Text())
{
  folder = Folder;
  Set();
}

void myMenuFolderItem::Set(void)
{
  if (folder->SubItems() && folder->SubItems()->Count())
     SetText(cString::sprintf("%s...", folder->Text()));
  else
     SetText(folder->Text());
}

// --- myMenuEditFolder ------------------------------------------------------

class myMenuEditFolder : public cOsdMenu {
private:
  cList<cNestedItem> *list;
  cNestedItem *folder;
  char name[PATH_MAX];
  eOSState Confirm(void);
public:
  myMenuEditFolder(const char *Dir, cList<cNestedItem> *List, cNestedItem *Folder = NULL);
  cString GetFolder(void);
  virtual eOSState ProcessKey(eKeys Key);
  };

myMenuEditFolder::myMenuEditFolder(const char *Dir, cList<cNestedItem> *List, cNestedItem *Folder)
:cOsdMenu(Folder ? tr("Edit folder") : tr("New folder"), 12)
{
  SetMenuCategory(mcFolder);
  list = List;
  folder = Folder;
  if (folder)
     strn0cpy(name, folder->Text(), sizeof(name));
  else {
     *name = 0;
     cRemote::Put(kRight, true); // go right into string editing mode
     }
  if (!isempty(Dir)) {
     cOsdItem *DirItem = new cOsdItem(Dir);
     DirItem->SetSelectable(false);
     Add(DirItem);
     }
  Add(new cMenuEditStrItem( tr("Name"), name, sizeof(name)));
}

cString myMenuEditFolder::GetFolder(void)
{
  return folder ? folder->Text() : "";
}

eOSState myMenuEditFolder::Confirm(void)
{
  if (!folder || strcmp(folder->Text(), name) != 0) {
     // each name may occur only once in a folder list
     for (cNestedItem *Folder = list->First(); Folder; Folder = list->Next(Folder)) {
         if (strcmp(Folder->Text(), name) == 0) {
            Skins.Message(mtError, tr("Folder name already exists!"));
            return osContinue;
            }
         }
     char *p = strpbrk(name, "\\{}#~"); // FOLDERDELIMCHAR
     if (p) {
        Skins.Message(mtError, cString::sprintf(tr("Folder name must not contain '%c'!"), *p));
        return osContinue;
        }
     }
  if (folder)
     folder->SetText(name);
  else
     list->Add(folder = new cNestedItem(name));
  return osEnd;
}

eOSState myMenuEditFolder::ProcessKey(eKeys Key)
{
  eOSState state = cOsdMenu::ProcessKey(Key);

  if (state == osUnknown) {
     switch (Key) {
       case kOk:     return Confirm();
       case kRed:
       case kGreen:
       case kYellow:
       case kBlue:   return osContinue;
       default: break;
       }
     }
  return state;
}

// --- myMenuFolder -----------------------------------------------------------

myMenuFolder::myMenuFolder(const char *Title, cNestedItemList *NestedItemList, const char *Path, int WhatToDo)
:cOsdMenu(Title)
{
  SetMenuCategory(mcFolder);
  list = nestedItemList = NestedItemList;
  firstFolder = NULL;
  editing = false;
  helpKeys = -1;
  whatToDo = WhatToDo;
  Set();
  DescendPath(Path);
  Display();
  SetHelpKeys();
}

myMenuFolder::myMenuFolder(const char *Title, cList<cNestedItem> *List, cNestedItemList *NestedItemList, const char *Dir, const char *Path, int WhatToDo)
:cOsdMenu(Title)
{
  SetMenuCategory(mcFolder);
  list = List;
  nestedItemList = NestedItemList;
  dir = Dir;
  firstFolder = NULL;
  editing = false;
  helpKeys = -1;
  whatToDo = WhatToDo;
  Set();
  DescendPath(Path);
  Display();
  SetHelpKeys();
}

void myMenuFolder::SetHelpKeys(void)
{
  if (HasSubMenu())
     return;
  int NewHelpKeys = 0;
  if (firstFolder)
     NewHelpKeys = 1;
  if (NewHelpKeys != helpKeys) {
     helpKeys = NewHelpKeys;
   if (whatToDo == 3)
     SetHelp(tr("Button$Cancel"), tr("Button$New"), firstFolder ? tr("Button$Delete") : NULL, firstFolder ? tr("Button$Copy") : NULL);
   else if (whatToDo == 2)
     SetHelp(tr("Button$Cancel"), tr("Button$New"), firstFolder ? tr("Button$Delete") : NULL, firstFolder ? tr("Button$Move") : NULL);
   else
     SetHelp(NewHelpKeys > 0 ? tr("Button$Open") : NULL, tr("Button$New"), firstFolder ? tr("Button$Delete") : NULL, firstFolder ? tr("Button$Edit") : NULL);
     }
}

#define FOLDERDELIMCHARSUBST 0x01
static void AddRecordingFolders(const cRecordings *Recordings, cList<cNestedItem> *List, char *Path)
{
  if (Path) {
     char *p = strchr(Path, FOLDERDELIMCHARSUBST);
     if (p)
        *p++ = 0;
     cNestedItem *Folder;
     for (Folder = List->First(); Folder; Folder = List->Next(Folder)) {
         if (strcmp(Path, Folder->Text()) == 0)
            break;
         }
     if (!Folder)
        List->Add(Folder = new cNestedItem(Path));
     if (p) {
        Folder->SetSubItems(true);
        AddRecordingFolders(Recordings, Folder->SubItems(), p);
        }
     }
  else {
     cStringList Dirs;
     for (const cRecording *Recording = Recordings->First(); Recording; Recording = Recordings->Next(Recording)) {
         cString Folder = Recording->Folder();
         strreplace((char *)*Folder, FOLDERDELIMCHAR, FOLDERDELIMCHARSUBST); // makes sure parent folders come before subfolders
         if (Dirs.Find(Folder) < 0)
            Dirs.Append(strdup(Folder));
         }
     Dirs.Sort();
     for (int i = 0; i < Dirs.Size(); i++) {
         if (char *s = Dirs[i])
            AddRecordingFolders(Recordings, &Folders, s);
         }
     }
}

void myMenuFolder::Set(const char *CurrentFolder)
{
  static cStateKey RecordingsStateKey;
  if (list == &Folders) {
     if (const cRecordings *Recordings = cRecordings::GetRecordingsRead(RecordingsStateKey)) {
        AddRecordingFolders(Recordings, &Folders, NULL);
        RecordingsStateKey.Remove();
        }
     }
  firstFolder = NULL;
  Clear();
  if (!isempty(dir)) {
     cOsdItem *DirItem = new cOsdItem(dir);
     DirItem->SetSelectable(false);
     Add(DirItem);
     }
  list->Sort();
  for (cNestedItem *Folder = list->First(); Folder; Folder = list->Next(Folder)) {
      cOsdItem *FolderItem = new myMenuFolderItem(Folder);
      Add(FolderItem, CurrentFolder ? strcmp(Folder->Text(), CurrentFolder) == 0 : false);
      if (!firstFolder)
         firstFolder = FolderItem;
      }
}

void myMenuFolder::DescendPath(const char *Path)
{
  if (Path) {
     const char *p = strchr(Path, FOLDERDELIMCHAR);
     if (p) {
        for (myMenuFolderItem *Folder = (myMenuFolderItem *)firstFolder; Folder; Folder = (myMenuFolderItem *)Next(Folder)) {
            if (strncmp(Folder->Folder()->Text(), Path, p - Path) == 0) {
               SetCurrent(Folder);
               if (Folder->Folder()->SubItems() && strchr(p + 1, FOLDERDELIMCHAR))
                  AddSubMenu(new myMenuFolder(Title(), Folder->Folder()->SubItems(), nestedItemList, !isempty(dir) ? *cString::sprintf("%s%c%s", *dir, FOLDERDELIMCHAR, Folder->Folder()->Text()) : Folder->Folder()->Text(), p + 1, whatToDo));
               break;
               }
            }
        }
    }
}

eOSState myMenuFolder::Select(bool Open)
{
  if (firstFolder) {
     myMenuFolderItem *Folder = (myMenuFolderItem *)Get(Current());
     if (Folder) {
        if (Open) {
           Folder->Folder()->SetSubItems(true);
           return AddSubMenu(new myMenuFolder(Title(), Folder->Folder()->SubItems(), nestedItemList, !isempty(dir) ? *cString::sprintf("%s%c%s", *dir, FOLDERDELIMCHAR, Folder->Folder()->Text()) : Folder->Folder()->Text(), NULL, whatToDo));
           }
        else
           return osEnd;
        }
     }
  return osContinue;
}

eOSState myMenuFolder::New(void)
{
  editing = true;
  return AddSubMenu(new myMenuEditFolder(dir, list));
}

eOSState myMenuFolder::Delete(void)
{
  if (!HasSubMenu() && firstFolder) {
     myMenuFolderItem *Folder = (myMenuFolderItem *)Get(Current());
     if (Folder && Interface->Confirm(Folder->Folder()->SubItems() ? tr("Delete folder and all sub folders?") : tr("Delete folder?"))) {
        list->Del(Folder->Folder());
        Del(Folder->Index());
        firstFolder = Get(isempty(dir) ? 0 : 1);
        Display();
        SetHelpKeys();
        nestedItemList->Save();
        }
     }
  return osContinue;
}

eOSState myMenuFolder::Edit(void)
{
  if (!HasSubMenu() && firstFolder) {
     myMenuFolderItem *Folder = (myMenuFolderItem *)Get(Current());
     if (Folder) {
        editing = true;
        return AddSubMenu(new myMenuEditFolder(dir, list, Folder->Folder()));
        }
     }
  return osContinue;
}

eOSState myMenuFolder::SetFolder(void)
{
  if (myMenuEditFolder *mef = dynamic_cast<myMenuEditFolder *>(SubMenu())) {
     Set(mef->GetFolder());
     SetHelpKeys();
     Display();
     nestedItemList->Save();
     }
  return CloseSubMenu();
}

cString myMenuFolder::GetFolder(void)
{
  if (firstFolder) {
     myMenuFolderItem *Folder = (myMenuFolderItem *)Get(Current());
     if (Folder) {
        if (myMenuFolder *mf = dynamic_cast<myMenuFolder *>(SubMenu()))
           return cString::sprintf("%s%c%s", Folder->Folder()->Text(), FOLDERDELIMCHAR, *mf->GetFolder());
        return Folder->Folder()->Text();
        }
     }
  return "";
}

eOSState myMenuFolder::ProcessKey(eKeys Key)
{
  if (!HasSubMenu())
     editing = false;
  eOSState state = cOsdMenu::ProcessKey(Key);

  if (state == osUnknown) {
     switch (Key) {
       case kOk:     return Select(true);
       case kRed:    return osUser6;
       case kGreen:  return New();
       case kYellow: return Delete();
       case kBlue:   return Select(false);
       default:      state = osContinue;
       }
     }
  else if (state == osEnd && HasSubMenu() && editing)
     state = SetFolder();
  SetHelpKeys();
  return state;
}

// --- myMenuPathEdit ---------------------------------------------------------

myMenuPathEdit::myMenuPathEdit(const char *Path, int WhatTodoPath)
:cOsdMenu("", 12)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  SetMenuCategory(mcRecordingEdit);
  path = Path;
  *folder = 0;
  *name = 0;
  whatTodoPath = WhatTodoPath;
  buttonAction = NULL;
  actionCancel = NULL;
  buttonFolder = NULL;
  doCopy = (whatTodoPath ==3) ? "True" : NULL;
  doMove = (whatTodoPath ==2) ? "True" : NULL;
  doName = (whatTodoPath ==1) ? "True" : NULL;
  doAll  = (whatTodoPath ==0) ? "True" : NULL;
  extraAction = false;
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
//  dsyslog ("%s %s %d whatTodoPath = %i\n", __FILE__, __func__,  __LINE__, whatTodoPath);
  oldFolder = folder;
  cOsdItem *p;
  if (doAll || doMove || doCopy) {
     Add(p = folderItem = new cMenuEditStrItem(tr("Folder"), folder, sizeof(folder)));
     p->SetSelectable(!pathIsInUse);
     }
  if (doAll || doName) {
     Add(p = new cMenuEditStrItem(tr("Name"), name, sizeof(name)));
     p->SetSelectable(!pathIsInUse);
     }
  if (pathIsInUse) {
     Add(new cOsdItem("", osUnknown, false));
     Add(new cOsdItem(tr("This folder is currently in use - no changes are possible!"), osUnknown, false));
     }
  if (!pathIsInUse && (doMove || doCopy)) {
     cRemote::Put(kRed, false);
     }
  else if (!pathIsInUse && doName) {
     cRemote::Put(kRight, false);
     }
  else {
     Display();
     SetHelpKeys();
     }
}

void myMenuPathEdit::SetHelpKeys(void)
{
  if (whatTodoPath >= 2)
     return;
  if (doAll)
     buttonFolder = !pathIsInUse ? tr("Button$Folder") : NULL;
  buttonAction = NULL;
  actionCancel = NULL;
  doCopy = NULL;
  doMove = NULL;
//  if ((pathIsInUse & ruMove) != 0)
//     buttonAction = actionCancel = ((pathIsInUse & ruPending) != 0) ? tr("Button$Cancel moving") : tr("Button$Stop moving");
//  else if ((pathIsInUse & ruCopy) != 0)
//     buttonAction = actionCancel = ((pathIsInUse & ruPending) != 0) ? tr("Button$Cancel copying") : tr("Button$Stop copying");
  if (extraAction)
     buttonAction = doCopy = tr("Button$Move");
  else
     buttonAction = doMove = tr("Button$Copy");
  SetTitle((pathIsInUse || doAll) ? tr("Edit path") : doCopy ? tr("Edit path (Copy)") : tr("Edit path (Move)"));
  Display();
  SetHelp(buttonFolder, NULL, NULL, (pathIsInUse || doName) ? NULL : buttonAction);
}

eOSState myMenuPathEdit::SetFolder(void)
{
  if (myMenuFolder *mf = dynamic_cast<myMenuFolder *>(SubMenu())) {
     strn0cpy(folder, mf->GetFolder(), sizeof(folder));
     SetCurrent(folderItem);
     Display();
     }
  return CloseSubMenu();
}

eOSState myMenuPathEdit::Folder(void)
{
  return AddSubMenu(new myMenuFolder(tr("Select folder"), &Folders, path, whatTodoPath));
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
     int NumRecordings = 0;
     {
     LOCK_RECORDINGS_READ;
     NumRecordings = Recordings->GetNumRecordingsInPath(path);
     }
     if (NumRecordings > 1 && !Interface->Confirm(doCopy ? cString::sprintf(tr("Copy entire folder containing %d recordings?"), NumRecordings) : cString::sprintf(tr("Move entire folder containing %d recordings?"), NumRecordings)))
        return osContinue;
     bool Error = false;
     if (doCopy) {
        {
          LOCK_RECORDINGS_WRITE;
          Recordings->SetExplicitModify();
          Error = !Recordings->CopyRecordings(path, NewPath);
          if (!Error)
             Recordings->SetModified();
        }
        if (Error) {
           Skins.Message(mtError, tr("Error while copying folder!"));
           return osContinue;
           }
        }
     else {
        {
          LOCK_RECORDINGS_WRITE;
          Recordings->SetExplicitModify();
          Error = !Recordings->MoveRecordings(path, NewPath);
          if (!Error)
             Recordings->SetModified();
        }
        if (Error) {
           Skins.Message(mtError, tr("Error while moving folder!"));
           return osContinue;
           }
        }
     if (doCopy)
        return  osUserRecCopied;
     if (strcmp(folder, oldFolder))
        return osUserRecMoved;
     return osUserRecRenamed;
     }
  return osBack;
}

eOSState myMenuPathEdit::ProcessKey(eKeys Key)
{
  eOSState state = cOsdMenu::ProcessKey(Key);
  if (state == osUnknown) {
     if (!pathIsInUse) {
        switch (Key) {
          case kRed:  return !doName ? Folder() : osContinue;
          case kBlue: extraAction = !extraAction; SetHelpKeys(); return osContinue;
          case kOk:   return ApplyChanges();
          case kYellow:
          case kGreen:
          default: break;
          }
        }
     else if (Key == kOk)
        return osBack;
     }
  else if (state == osEnd && HasSubMenu()) {
     state = SetFolder();
     if (doMove || doCopy)
        return ApplyChanges();
     }
  else if ((state == osUser6 && Key == kRed) || (!HasSubMenu() && Key == kBack)) {
//     dsyslog ("%s %s %d state = %i Key = %i\n", __FILE__, __func__,  __LINE__, state, Key);
     return osBack;
     }
  return state;
}

// --- myMenuRecordingEdit ----------------------------------------------------

myMenuRecordingEdit::myMenuRecordingEdit(const cRecording *Recording, int WhatTodoRec)
:cOsdMenu("", 12)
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
  buttonExtraAction = NULL;
  buttonDeleteMarks = NULL;
  actionCancel = NULL;
  doCut = NULL;
  doRest = (whatTodoRec == 4) ? "True" : NULL;
  doCopy = (whatTodoRec == 3) ? "True" : NULL;
  doMove = (whatTodoRec == 2) ? "True" : NULL;
  doName = (whatTodoRec == 1) ? "True" : NULL;
  doAll  = (whatTodoRec == 0) ? "True" : NULL;
  extraAction = false;
  recordingIsInUse = ruNone;
  Set();
  if (!recordingIsInUse && doName)
     cRemote::Put(kRight);
}

void myMenuRecordingEdit::Set(void)
{
  int current = Current();
  Clear();
  dsyslog ("%s %s %d whatTodoRec = %i\n", __FILE__, __func__,  __LINE__, whatTodoRec);
  recordingIsInUse = recording->IsInUse();
  cOsdItem *p;
  if (doAll || doMove || doCopy) {
     Add(p = folderItem = new cMenuEditStrItem(tr("Folder"), folder, sizeof(folder)));
     p->SetSelectable(!recordingIsInUse);
     }
  if (doAll || doName) {
     Add(p = nameItem = new cMenuEditStrItem(tr("Name"), name, sizeof(name)));
     p->SetSelectable(!recordingIsInUse);
     }
  if (doAll || doRest) {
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
  if (!recordingIsInUse && !doAll && (doMove || doCopy)) {
     dsyslog ("%s %s %d (doMove || doCopy)\n", __FILE__, __func__,  __LINE__);
     Folder();
     }
/*  else if (!recordingIsInUse && doName) {
     dsyslog ("%s %s %d (doName)\n", __FILE__, __func__,  __LINE__);
     cRemote::Put(kRight);
     cRemote::Put(kLeft);
     }*/
  else {
    Display();
    SetHelpKeys();
  }
}

void myMenuRecordingEdit::SetHelpKeys(void)
{
  if (doAll)
     buttonFolder = !recordingIsInUse ? tr("Button$Folder") : NULL;
  buttonAction = NULL;
  buttonExtraAction = NULL;
  buttonDeleteMarks = NULL;
  actionCancel = NULL;
  doCut = NULL;
//  doCopy = NULL;
//  doMove = NULL;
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
  if (doAll)
     if (extraAction)
        buttonExtraAction = doCopy = tr("Button$Move");
     else 
        buttonExtraAction = doMove = tr("Button$Copy");
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  SetTitle((actionCancel || doName || doRest) ? tr("Edit recording") : doCopy ? tr("Edit recording (Copy)") : tr("Edit recording (Move)"));
  Display();
  SetHelp(buttonFolder, buttonAction, buttonDeleteMarks, (actionCancel || doName || doRest) ? NULL : buttonExtraAction);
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
  if (myMenuFolder *mf = dynamic_cast<myMenuFolder *>(SubMenu())) {
     strn0cpy(folder, mf->GetFolder(), sizeof(folder));
     SetCurrent(folderItem);
     Display();
     }
  return CloseSubMenu();
}

eOSState myMenuRecordingEdit::Folder(void)
{
  return AddSubMenu(new myMenuFolder(tr("Select folder"), &Folders, recording->Name(), whatTodoRec));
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
  cString OldFolder = Recording->Folder();
  cString NewName = *folder ? cString::sprintf("%s%c%s", folder, FOLDERDELIMCHAR, name) : name;
  NewName.CompactChars(FOLDERDELIMCHAR);
  if (strcmp(NewName, Recording->Name())) {
     if (doCopy) {
//        dsyslog ("%s %s %d OldName = '%s' OldFolder = '%s'\n", __FILE__, __func__,  __LINE__, (const char*)OldName, (const char*)OldFolder);
//        dsyslog ("%s %s %d NewName = '%s' RecordingName = '%s'\n", __FILE__, __func__,  __LINE__, (const char*)NewName, Recording->Name());
//        dsyslog ("%s %s %d FromName = '%s' ToName = '%s'\n", __FILE__, __func__,  __LINE__, (const char*)FromName, (const char*)ToName);
//        dsyslog ("%s %s %d FileName = '%s'\n", __FILE__, __func__,  __LINE__, (const char*)FileName);
        if (!Recording->CopyName(NewName)) {
           StateKey.Remove(Modified);
           Skins.Message(mtError, tr("Error while copying folder/name!"));
           return osContinue;
           }
        }
     else {
        if (!Recording->ChangeName(NewName)) {
           StateKey.Remove(Modified);
           Skins.Message(mtError, tr("Error while changing folder/name!"));
           return osContinue;
           }
        }
     Modified = true;
     }
  if (Modified) {
     eOSState  state = osUserRecRenamed;
     if (doCopy)
        state = osUserRecCopied;
     if (strcmp(Recording->Folder(), OldFolder))
        state = osUserRecMoved;
     Recordings->TouchUpdate();
     StateKey.Remove(Modified);
     return state;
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
       case kBlue:   extraAction = !extraAction; SetHelpKeys(); return osContinue;
       case kOk:     return !recordingIsInUse ? ApplyChanges() : osBack;
       default: break;
       }
     }
  else if (state == osEnd && HasSubMenu()) {
     state = SetFolder();
     if (doMove || doCopy)
        return !recordingIsInUse ? ApplyChanges() : osBack;
     }
  else if ((state == osUser6 && Key == kRed) || (!HasSubMenu() && Key == kBack)) {
//     dsyslog ("%s %s %d state = %i Key = %i\n", __FILE__, __func__,  __LINE__, state, Key);
     return osBack; // close the edit menu
     }
  return state;
}

// --- myMenuRecording -------------------------------------------------------
myMenuRecording::myMenuRecording(const cRecording *Recording, bool WithButtons, bool DeletedRecording)
:cOsdMenu(trVDR("Recording info"))
{
  SetMenuCategory(mcRecordingInfo);
  recording = Recording;
  originalFileName = recording->FileName();
  withButtons = WithButtons;
  deletedRecording = DeletedRecording;
  if(withButtons)
    SetHelp(tr("Button$Play"), tr("Button$Rewind"), tr("Button$Details"), tr("Button$Back"));
}

bool myMenuRecording::RefreshRecording(void)
{
  if (const cRecordings *Recordings = deletedRecording ? cRecordings::GetDeletedRecordingsRead(recordingsStateKey) : cRecordings::GetRecordingsRead(recordingsStateKey)) {
     if ((recording = Recordings->GetByName(originalFileName)) != NULL) {
        if (!mysetup.UseVDRsRecInfoMenu)
           recordingsStateKey.Remove();
        Display();
        }
     else {
        recordingsStateKey.Remove();
        Skins.Message(mtWarning, tr("Recording vanished!"));
        return false;
        }
     if (mysetup.UseVDRsRecInfoMenu)
        recordingsStateKey.Remove();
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

    {
    LOCK_CHANNELS_READ;
    if (const cChannel *channel = Channels->GetByChannelID(((cRecordingInfo*)recording->Info())->ChannelID()))
       text << tr("Channel") << ": " << *ChannelString(channel,0) << "\n";
    }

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
                       Key=kOk; // will play the recording, even if recording commands are defined
      case kGreen:  if (!withButtons)
                       break;
                    cRemote::Put(Key, true);
                    // continue with osBack to close the info menu and process the key
      case kYellow: return AddSubMenu(new myMenuRecordingEdit(recording, 4));
      case kOk:     return osBack;
      case kBlue:   if (withButtons)
                       return osBack;
                    break;
      default: break;
      }
    }
  return state;
}

// --- myMenuRecordingItem ---------------------------------------------------
myMenuRecordingItem::myMenuRecordingItem(const cRecording *Recording, int Level)
{
  recording = Recording;
  level = Level;
  name = NULL;
  totalEntries = newEntries = 0;
  isdvd = false;
  ishdd = false;
  dirismoving = false; //true;
  filename = Recording->FileName();
  int savedlevel = level;
  // get the level of this recording
//  dsyslog ("%s %s %d level = %i\n", __FILE__, __func__,  __LINE__, level);
  level = 0;
  const char *s = Recording->Name();
  while (*++s) {
     if (*s == '~')
        level++;
     }
//  dsyslog ("%s %s %d level = %i\n", __FILE__, __func__,  __LINE__, level);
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
#ifdef USE_WAREAGLEICON
        isdvd = Recording->IsDVD();
        ishdd = Recording->IsHDD();
#else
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
#endif /* WAREAGLEICON */
        if (MoveCutterThread.IsMoving(filename))
           titlebuffer << Icons::MovingRecording(); // moving recording
        else if (ishdd)
           titlebuffer << Icons::HDD(); // archive hdd
        else if (isdvd)
           titlebuffer << Icons::DVD(); // archive dvd
        else if(MoveCutterThread.IsCutting(filename))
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
  int Usage = Recording->IsInUse();
  if ((Usage & ruDst) != 0 && (Usage & (ruMove | ruCopy)) != 0)
     SetSelectable(false);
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
  dsyslog ("%s %s %d %i\n", __FILE__, __func__,  __LINE__, Level);
  SetMenuCategory(mcRecording);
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
  level = Setup.RecordingDirs ? Level : -1;
  filter = Filter;
  helpkeys = -1;
  editMenu = EditMenu = false;
  deletedRec = false;
  buttonRed = NULL;
  hadcutterthread = false;
  counter = 0;
  Ebene++;
  ebene = Ebene;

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
  Ebene--;
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}

int myMenuRecordings::FreeMB()
{
  if (lastFreeMB <= 0 || (time(NULL) - lastDiskSpaceCheck) > DISKSPACECHEK) {
     int freediskspace = 0;
//     dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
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
                 LOCK_DELETEDRECORDINGS_READ
                 for (const cRecording *rec = DeletedRecordings->First(); rec; rec = DeletedRecordings->Next(rec)) {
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
  if (MoveCutterThread.IsMoveListEmpty())
    buffer << Icons::MovingRecording();

  if (MoveCutterThread.IsCutterQueueEmpty())
    buffer << Icons::Scissor();

  if (MoveCutterThread.IsMoveListEmpty() || MoveCutterThread.IsCutterQueueEmpty())
    buffer << ' ';

  if (base)
    buffer << base;
  else
    buffer << trVDR("Recordings");

  if(mysetup.SetRecordingCat == 0){
    int freemb = FreeMB();
    LOCK_RECORDINGS_READ
    double MBperMinute = Recordings->MBperMinute();
    int minutes = int(double(freemb) / (MBperMinute > 0 ? MBperMinute : MB_PER_MINUTE));

    buffer << " ("
           << minutes/60 << ":"
           << setw(2) << setfill('0') << minutes%60 << " "
           << trVDR("free")
           << ")";
  }

  SetTitle(buffer.str().c_str());
}

void myMenuRecordings::SetHelpKeys(void)
{
  bool deletedrec = false;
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
              if (MoveCutterThread.IsMoving(ri->Recording()->FileName()) || MoveCutterThread.IsCutting(ri->Recording()->FileName()))
                newhelpkeys = 5;
              }
            }
          if(MoveCutterThread.IsMoving(ri->Recording()->FileName()) || MoveCutterThread.IsCutting(ri->Recording()->FileName()))
            newhelpkeys = 3;
          }
        }
      {
      LOCK_DELETEDRECORDINGS_READ;
      if (DeletedRecordings->Count())
         deletedrec = true;
      else
         deletedrec = false;
      }
      if (newhelpkeys != helpkeys  || EditMenu != editMenu || deletedrec != deletedRec) {
//         dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
         if (newhelpkeys == 1)
            buttonRed = editMenu ? tr("Button$Rename") : deletedrec ? tr("Button$UNDELETE") : RecordingDirCommands.Count() ? tr("Button$Commands") : tr("Button$Open");
         else if (newhelpkeys > 1 && newhelpkeys < 6)
            buttonRed = editMenu ? tr("Button$Rename") : deletedrec ? tr("Button$UNDELETE") : RecordingCommands.Count() ? tr("Button$Commands") : tr("Button$Play");
         else
            buttonRed = deletedrec ? tr("Button$UNDELETE") : tr("Button$Open");

         switch (newhelpkeys) {
           case 0: SetHelp(NULL); break;
	   case 1: SetHelp(buttonRed, editMenu ? tr("Button$Move") : NULL, editMenu ? NULL : tr("Button$Edit"), editMenu ? tr("Button$Copy") : NULL); break;
	   case 2: SetHelp(buttonRed, editMenu ? tr("Button$Move") : tr("Button$Rewind"), editMenu ? tr("Button$Delete") : tr("Button$Edit"), editMenu ? tr("Button$Copy") : tr("Button$Info")); break;
           case 3: SetHelp(buttonRed, tr("Button$Rewind"), tr("Button$Cancel"), tr("Button$Info")); break;
           case 4: SetHelp(buttonRed, tr("Button$Rewind"), tr("Button$Edit"), NULL); break;
           case 5: SetHelp(buttonRed, tr("Button$Rewind"), tr("Button$Cancel"), NULL); break;
           case 6: SetHelp(buttonRed, NULL, tr("Button$Cancel")); break;
           }
      }
      helpkeys = newhelpkeys;
      deletedRec = deletedrec;
      EditMenu = editMenu;
    }
  }
}

// create the menu list
void myMenuRecordings::Set(bool Refresh)
{
  if ((ebene == Ebene) && cRecordings::GetRecordingsRead(recordingsStateKey)) {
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
#ifdef USE_PINPLUGIN
     bool hidepinprotectedrecs = false;
     if (cPlugin *pinplugin = cPluginManager::GetPlugin("pin"))
        hidepinprotectedrecs = pinplugin->SetupParse("hideProtectedRecordings","1");
#endif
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
#ifdef USE_PINPLUGIN
              if (!(hidepinprotectedrecs && cStatus::MsgReplayProtected(Recording, Item->Name(), base, Item->IsDirectory(), true))) {
#endif
                 Add(Item);
                 LastItem = Item;
                 if (Item->IsDirectory())
                    LastDir = Item;
#ifdef USE_PINPLUGIN
                 }
              else
                 lastitem=NULL;
#endif
              }
           else
              delete Item;
           if (LastItem || LastDir) {
              if (LastItem) {
                 if (MoveCutterThread.IsMoving(Recording->FileName()))
                    LastItem->SetDirIsMoving(true);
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
//     dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
     SetMenuSortMode(RecordingsSortMode == rsmName ? msmName : msmTime);
     recordingsStateKey.Remove(false); // sorting doesn't count as a real modification
     ForceFreeMbUpdate();
     Title();
     if (Refresh) {
//        dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
        SetHelpKeys();
        Display();
        }
     }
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
  if (myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current())) {
#ifdef USE_PINPLUGIN
    if (cStatus::MsgReplayProtected(ri->Recording(), ri->Name(), base, ri->IsDirectory()) == true)
      return osContinue;
#endif
    if (ri->IsDirectory())
      Open();
    else {
      if (ri->Recording()) {
//        dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
        if (ri->IsHDD()) {
           if (!MountHDD(ri->Recording()->FileName()))
              return osContinue;
           }
	else if (ri->IsDVD()) {
           int i = 0;
           i = (MountDVD(ri->Recording()->FileName()));
//           dsyslog ("%s %s %d %i\n", __FILE__, __func__,  __LINE__, i);
           if (i == 0) return osContinue;
           else if (i == 2) return osEnd;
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

bool myMenuRecordings::MountHDD(const char *Name)
{
  cString msg;
  const char *name = NULL;
  char path[MaxFileName];
  char hddnr[BUFSIZ];
  cString buffer;
  FILE *f;

  buffer = cString::sprintf("%s/hdd.vdr", Name);
  if ((f = fopen(buffer, "r")) != NULL) {
     // get the hdd id
     if (fgets(hddnr, sizeof(hddnr), f)) {
        char *p = strchr(hddnr, '\n');
        if (p)
           *p = 0;
        }
     fclose(f);
     }
  if (Interface->Confirm(tr("Please attach Archive-HDD %s"), *hddnr)) {
     // recording is an archive hdd
     strcpy(path, Name);
     name = strrchr(path, '/') + 1;
     msg = cString::sprintf("hddarchive.sh mount \"%s\" '%s'", *strescape(path, "'"), *strescape(name, "'\\\"$"));
     isyslog("[extrecmenu] calling %s to mount Archive-HDD", *msg);
     int result = SystemExec(msg);
     isyslog("[extrecmenu] hddarchive.sh returns %d", result);
     if (result) {
        result = result/256;
        if (result == 1)
           Skins.Message(mtError, tr("Error while mounting Archive-HDD!"));
        if (result == 3)
           Skins.Message(mtError, tr("Recording not found on Archive-HDD!"));
        if (result == 4)
           Skins.Message(mtError, tr("Error while linking [0-9]*.vdr!"));
        if (result == 5)
           Skins.Message(mtError, tr("sudo or mount --bind / umount error (vfat system)"));
        if (result == 127)
           Skins.Message(mtError, tr("Script 'hddarchive.sh' not found!"));
        return false;
        }
     washdd = true;
     }
  else {
     return false;
     }
  return true;
}

int myMenuRecordings::MountDVD(const char *Name)
{
  cString msg;
  const char *name = NULL;
  char path[MaxFileName];
  bool isvideodvd = false;
  char dvdnr[BUFSIZ];
  cString buffer;
  FILE *f;

  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  buffer = cString::sprintf("%s/dvd.vdr", Name);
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
  if (Interface->Confirm(cString::sprintf(tr("Please insert DVD %s"), dvdnr))) {
     // recording is a video dvd
     if (isvideodvd) {
        cPlugin *plugin = cPluginManager::GetPlugin("dvd");
        if (plugin) {
           cOsdObject *osd=plugin->MainMenuAction();
           delete osd;
           osd = NULL;
           return 2;
           }
        else {
           Skins.Message(mtError, tr("DVD plugin is not installed!"));
           return false;
           }
        }
     // recording is an archive dvd
     else {
        strcpy(path, Name);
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
           return false;
           }
        wasdvd = true;
        }
     }
  else {
     return false;
     }
  return true;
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
//  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  editMenu = false;
  if (HasSubMenu() || Count()==0)
    return osContinue;
  myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current());
  if (ri && !ri->IsDirectory()) {
     if (Interface->Confirm(trVDR("Delete recording?"))) {
        if (cRecordControl *rc = cRecordControls::GetRecordControl(ri->Recording()->FileName())) {
           if (Interface->Confirm(trVDR("Timer still recording - really delete?"))) {
              if (cTimer *Timer = rc->Timer()) {
                 LOCK_TIMERS_WRITE;
                 Timer->Skip();
                 cRecordControls::Process(Timers, time(NULL));
                 if (Timer->IsSingleEvent()) {
                    Timers->Del(Timer);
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
           Recordings->DelByName(FileName);
           cOsdMenu::Del(Current());
           SetHelpKeys();
           ForceFreeMbUpdate();
           Recordings->SetModified();
           recordingsStateKey.Remove();
           Display();
           if (!Count()) {
//              dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
              return osUserRecEmpty;
              }
//           dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
           return osUserRecRemoved;
           }
        else
           Skins.Message(mtError, trVDR("Error while deleting recording!"));
        recordingsStateKey.Remove();
        }
     }
  SetHelpKeys();
//  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  return osContinue;
}

// renames a recording
eOSState myMenuRecordings::MoveRename(int i)
{
  editMenu = false;
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  if (myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current())) {
     if (ri->IsDirectory())
        return AddSubMenu(new myMenuPathEdit(cString(ri->Recording()->Name(), strchrn(ri->Recording()->Name(), FOLDERDELIMCHAR, ri->Level() + 1)), i));
     else if (ri->Recording())
        return AddSubMenu(new myMenuRecordingEdit(ri->Recording(), i));
  }
  return osContinue;
}

// edit details of a recording
eOSState myMenuRecordings::Details(void)
{
  editMenu = false;
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  if (myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current())) {
     if (ri->Recording())
        return AddSubMenu(new myMenuRecordingEdit(ri->Recording(), 4));
     }
  return osContinue;
}

// opens an info screen to a recording
eOSState myMenuRecordings::Info(void)
{
//  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  if (HasSubMenu() || Count()==0)
    return osContinue;
  if (myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current())) {
     if (ri->IsDirectory())
        return osContinue;
     else {
        if (mysetup.UseVDRsRecInfoMenu && (!ri->Recording() || (ri->Recording() && !ri->Recording()->Info()->Title())))
           return osContinue;
        else
           return AddSubMenu(new myMenuRecording(ri->Recording(), true));
        }
     }
  return osContinue;
}

// execute a command for a recording
eOSState myMenuRecordings::Commands(eKeys Key)
{
  if (HasSubMenu() || Count()==0)
    return osContinue;

  if (myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current())) {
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
        if (-1 == asprintf(&parameter, "\"%s\"", *strescape(ri->Recording()->FileName(), "\\\"$")))
           parameter=NULL;
        }
     cMenuCommands *menu;
     eOSState state = AddSubMenu(menu = new cMenuCommands(trVDR("Recording commands"), ri->IsDirectory() ? &RecordingDirCommands : &RecordingCommands, parameter ? parameter : ""));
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
/*
eOSState myMenuRecordings::Yellow(void)
{
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current());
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
           {
           LOCK_RECORDINGS_READ;
           for (const cRecording *recording = Recordings->First(); recording; recording = Recordings->Next(recording)) {
               if (!strncmp(path.c_str(), recording->Name(), path.length()))
                  MoveCutterThread.CancelMove(recording->FileName());
               }
           }
           Set(true);
           }
        }
     else {
        SetHelp(tr("Button$Rename"), tr("Button$Move"), NULL, tr("Details"));
        editMenu = true;
        }
     }
  else {
     if (const cRecording *recording = ri->Recording()) {
#ifdef USE_PINPLUGIN
        if (cStatus::MsgReplayProtected(recording, ri->Name(), base, ri->IsDirectory()) == true)
           break;
#endif
        if (MoveCutterThread.IsCutting(recording->FileName())) {
           if (Interface->Confirm(trVDR("Cancel editing?"))) {
              MoveCutterThread.CancelCut(recording->FileName());
              Set(true);
              }
           }
        else if (MoveCutterThread.IsMoving(recording->FileName())) {
           if (Interface->Confirm(tr("Cancel moving?"))) {
              MoveCutterThread.CancelMove(recording->FileName());
              Set(true);
              }
           }
        else {
           SetHelp(tr("Button$Rename"), tr("Button$Move"), tr("Button$Delete"), !ri->IsDVD() && !ri->IsHDD() ? tr("Details") : NULL);
           editMenu = true;
           }
        }
     }
//  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  return osContinue;
}
*/
eOSState myMenuRecordings::ProcessKey(eKeys Key)
{
  if (!hadcutterthread && MoveCutterThread.Working()) {
//     dsyslog ("%s %s %d Cutterthread start\n", __FILE__, __func__,  __LINE__);
     hadcutterthread = true;
     }

  eOSState state = cOsdMenu::ProcessKey(Key);
/*
  if (!((state == osUnknown) || (state == osContinue)))
     dsyslog ("%s %s %d state = %i\n", __FILE__, __func__,  __LINE__, state);

  if (!(Key == kNone))
     dsyslog ("%s %s %d Key = %i\n", __FILE__, __func__,  __LINE__, Key);
*/
  if (state == osUnknown || state == osBack) {
     myMenuRecordingItem *ri = (myMenuRecordingItem*)Get(Current());

     if (editMenu) {
//        dsyslog ("%s %s %d Edit\n", __FILE__, __func__,  __LINE__);
        if (Key == kRed || Key == kGreen || Key == kYellow || (!ri->IsDVD() && !ri->IsHDD() && Key == kBlue) || Key == kBack)
           helpkeys = -1;
        }

     switch(Key) {
       case kPlayPause:
       case kPlay:
       case kOk:     return editMenu ? osContinue : Play();
       case kRed:    return editMenu ? MoveRename(1) :
                                       deletedRec ? AddSubMenu(new myMenuUndeleteRecordings()) :
                                                    (helpkeys > 0 && ri && ((ri->IsDirectory() && RecordingDirCommands.Count()) || (!ri->IsDirectory() && RecordingCommands.Count()))) ? Commands() : Play();
       case kGreen:  return editMenu ? MoveRename(2) : Rewind();
       case kYellow: if (!editMenu) {editMenu = true; SetHelpKeys(); return osContinue;} else return Delete();
       case kInfo:   return Info();
       case kBlue:   return editMenu ? MoveRename(3) : (ri && !ri->IsDVD() && !ri->IsHDD()) ? Info() : osContinue;
       case k0:      return Sort();
       case k1...k9: return editMenu ? osContinue : Commands(Key);
       case kBack:   if (editMenu) {editMenu = false; SetHelpKeys(); Key = kNone; state = osContinue;}
       default: break;
       }
//     dsyslog ("%s %s %d state = %i\n", __FILE__, __func__,  __LINE__, state);
     }
  else if (state == osUserRecRenamed) {
//     dsyslog ("%s %s %d RecRenamed\n", __FILE__, __func__,  __LINE__);
     // a recording or path was renamed, so let's refresh the menu
     CloseSubMenu(false);  // this is the myMenuRecordingEdit/myMenuPathEdit
     path = NULL;
     fileName = NULL;
     state = osContinue;
     }
  else if (state == osUserRecCopied) {
     dsyslog ("%s %s %d osUserRecCopied\n", __FILE__, __func__,  __LINE__);
     CloseSubMenu(false); // this is the myMenuRecordingEdit/myMenuPathEdit
     path = NULL;
     fileName = NULL;
     Set(); // the recording might have been copied into a new subfolder of this folder
     Display();
     state = osContinue;
     }
  else if (state == osUserRecMoved) {
//     dsyslog ("%s %s %d RecMoved\n", __FILE__, __func__,  __LINE__);
     // a recording was moved to a different folder, so let's delete the old item
     CloseSubMenu(false); // this is the myMenuRecordingEdit/myMenuPathEdit
     path = NULL;
     fileName = NULL;
     cOsdMenu::Del(Current());
     Set(); // the recording might have been moved into a new subfolder of this folder
     if (!Count())
        return osUserRecEmpty;
     Display();
     state = osUserRecRemoved;
     }
  else if (state == osUserRecRemoved) {
//     dsyslog ("%s %s %d RecRemoved\n", __FILE__, __func__,  __LINE__);
     // a recording was removed from a sub folder, so update the current item
     if (cOsdMenu *m = SubMenu()) {
        if (myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current())) {
           if (myMenuRecordingItem *riSub = (myMenuRecordingItem *)m->Get(m->Current()))
              ri->SetRecording(riSub->Recording());
           }
        }
     // no state change here, this report goes upstream!
     }
  else if (state == osUserRecEmpty) {
//     dsyslog ("%s %s %d RecEmpty\n", __FILE__, __func__,  __LINE__);
     // a subfolder became empty, so let's go back up
     CloseSubMenu(false); // this is the now empty submenu
     cOsdMenu::Del(Current()); // the menu entry of the now empty subfolder
     Set(); // in case a recording was moved into a new subfolder of this folder
     if (base && !Count()) // base: don't go up beyond the top level Recordings menu
        return state;
     Display();
     state = osContinue;
     }
  if (!HasSubMenu()) {
//     dsyslog ("%s %s %d !HasSubMenu\n", __FILE__, __func__,  __LINE__);
     Set(true);
     if (Key != kNone)
        SetHelpKeys();
     }

  if (hadcutterthread) {
     if (!MoveCutterThread.Working()) {
        hadcutterthread = false;
//        dsyslog ("%s %s %d Cutterthread Ende\n", __FILE__, __func__,  __LINE__);
        if (!Count()) {
           return osBack;
           }
        }
     if (counter == 5) {
        counter = 0;
        LOCK_RECORDINGS_WRITE; // to trigger a state change
        }
     counter++;
     }

//  if (!((state == osUnknown) || (state == osContinue)))
//     dsyslog ("%s %s %d state = %i\n", __FILE__, __func__,  __LINE__, state);
  return state;
}

// --- myMenuUndeleteRecordings --------------------------------------------------------

cString myMenuUndeleteRecordings::path;
cString myMenuUndeleteRecordings::fileName;

myMenuUndeleteRecordings::myMenuUndeleteRecordings(const char *Base, int Level, bool OpenSubMenus, const cRecordingFilter *Filter)
:cOsdMenu(Base ? Base : tr("Deleted Recordings"))
{
  dsyslog ("%s %s %d %i\n", __FILE__, __func__,  __LINE__, Level);
  SetMenuCategory(mcRecording);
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
  level = Setup.RecordingDirs ? Level : -1;
  filter = Filter;
  helpKeys = -1;
  Ebene++;
  ebene = Ebene;

  Display(); // this keeps the higher level menus from showing up briefly when pressing 'Back' during replay
  Set();
  if (Current() < 0)
     SetCurrent(First());
  else if (OpenSubMenus) {
     if (!*path || Level < strcountchr(path, FOLDERDELIMCHAR)) {
        if (Open(true))
           return;
        }
     }
  Display();
  SetHelpKeys();
}

myMenuUndeleteRecordings::~myMenuUndeleteRecordings()
{
  cRecordings::TouchUpdate();
  free(base);
  helpKeys = -1;
  Ebene--;
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}

void myMenuUndeleteRecordings::SetHelpKeys(void)
{
//  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  int NewHelpKeys = 0;
  if (myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current())) {
     if (ri->IsDirectory())
        NewHelpKeys = 1;
     else
        NewHelpKeys = 2;
     }
  switch (NewHelpKeys) {
    case 0: SetHelp(NULL); break;
    case 1: SetHelp(tr("Button$RECORDINGS")); break;
    case 2: SetHelp(tr("Button$RECORDINGS"), tr("Button$Undelete"), tr("Button$Destroy"),  tr("Button$Info"));
  }
}

void myMenuUndeleteRecordings::Set(bool Refresh)
{
  if ((ebene == Ebene) && cRecordings::GetDeletedRecordingsRead(recordingsStateKey)) {
     recordingsStateKey.Remove();
     const char *CurrentRecording = *fileName;
     cRecordings *DeletedRecordings = cRecordings::GetDeletedRecordingsWrite(recordingsStateKey); // write access is necessary for sorting!
     myMenuRecordingItem *LastItem = NULL;
     Clear();
     DeletedRecordings->Sort();
     for (cRecording *recording = DeletedRecordings->First(); recording; recording = DeletedRecordings->Next(recording)) { 
        if ((!filter || filter->Filter(recording)) && (!base || (strstr(recording->Name(), base) == recording->Name() && recording->Name()[strlen(base)] == FOLDERDELIMCHAR))) {
           myMenuRecordingItem *Item = new myMenuRecordingItem(recording, level);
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
              if (*path) {
                 if (strcmp(path, recording->Folder()) == 0)
                    SetCurrent(LastDir ? LastDir : LastItem);
                 }
              else if (CurrentRecording && strcmp(CurrentRecording, recording->FileName()) == 0)
                 SetCurrent(LastDir ? LastDir : LastItem);
              }
           if (LastDir)
              LastItem->IncrementCounter(recording->IsNew());
           }
        }
     recordingsStateKey.Remove(false);
//     dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
     if (Refresh) {
        Display();
        dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
        }
     }
}

bool myMenuUndeleteRecordings::Open(bool OpenSubMenus)
{
//  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current());
  if (ri && ri->IsDirectory() && (!*path || strcountchr(path, FOLDERDELIMCHAR) > 0)) {
     const char *t = ri->Name();
     cString buffer;
     if (base) {
        buffer = cString::sprintf("%s%c%s", base, FOLDERDELIMCHAR, t);
        t = buffer;
        }
     AddSubMenu(new myMenuUndeleteRecordings(t, level + 1, OpenSubMenus, filter));
     return true;
     }
  return false;
}

eOSState myMenuUndeleteRecordings::Info(void)
{
//  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  if (myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current())) {
     if (ri->IsDirectory())
        return osContinue;
     else
        return AddSubMenu(new myMenuRecording(ri->Recording(), false, true));
     }
  return osContinue;
}

eOSState myMenuUndeleteRecordings::Undelete(void)
{
//  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  if (myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current())) {
     if (ri->IsDirectory())
        return osContinue;
     else {
        if (Interface->Confirm(tr("Restore recording?"))) {
           cRecording *recording = ((cRecording *)ri->Recording());
           if (recording) {
              if (UndeleteRecording(recording)) {
                 cOsdMenu::Del(Current());
                 if (cRecordings *DeletedRecordings = cRecordings::GetDeletedRecordingsWrite(recordingsStateKey)) { // write access is necessary for sorting!
                    DeletedRecordings->Del(recording);
                    recordingsStateKey.Remove(true);
                    }
                 else
                    Skins.Message(mtError, tr("Error while removing recording!"));
                 Display();
                 if (!Count())
                    return osUserRecEmpty;
                 return osUserRecRemoved;
                 }
              else
                 Skins.Message(mtError, tr("Error while restoring recording!"));
              }
           }
        }
     }
  return osContinue;
}

eOSState myMenuUndeleteRecordings::Remove(void)
{
//  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  if (myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current())) {
     if (ri->IsDirectory())
        return osContinue;
     else {
        if (Interface->Confirm(tr("Delete recording?"))) {
           cRecording *recording = ((cRecording *)ri->Recording());
           if (recording) {
              if (recording->Remove()) {
                 cOsdMenu::Del(Current());
                 if (cRecordings *DeletedRecordings = cRecordings::GetDeletedRecordingsWrite(recordingsStateKey)) { // write access is necessary for sorting!
                    DeletedRecordings->Del(recording);
                    recordingsStateKey.Remove(true);
                    }
                 else
                    Skins.Message(mtError, tr("Error while removing recording!"));
                 Display();
                 if (!Count())
                    return osUserRecEmpty;
                 return osUserRecRemoved;
                 }
              else
                 Skins.Message(mtError, tr("Error while removing recording!"));
              }
           }
        }
     }
  return osContinue;
}

eOSState myMenuUndeleteRecordings::ProcessKey(eKeys Key)
{
  if (!hadcutterthread && MoveCutterThread.Working())
     hadcutterthread = true;

  eOSState state = cOsdMenu::ProcessKey(Key);
/*
  if (!((state == osUnknown) || (state == osContinue)))
     dsyslog ("%s %s %d state = %i\n", __FILE__, __func__,  __LINE__, state);

  if (!(Key == kNone))
     dsyslog ("%s %s %d Key = %i\n", __FILE__, __func__,  __LINE__, Key);
*/
  if (state == osUnknown) {
     switch (Key) {
       case kOk:     Open();
                     return osContinue;
       case kRed:    CloseSubMenu(false);
                     if (base)
                        return state; // closes all recording menus except for the top one
                     else
                        return osBack;
       case kGreen:  return Undelete();
       case kYellow: return Remove();
       case kBlue:   return Info();
       default: break;
       }
     }
  else if (state == osUserRecRemoved) {
     // a recording was removed from a sub folder, so update the current item
     if (cOsdMenu *m = SubMenu()) {
        if (myMenuRecordingItem *ri = (myMenuRecordingItem *)Get(Current())) {
           if (myMenuRecordingItem *riSub = (myMenuRecordingItem *)m->Get(m->Current()))
              ri->SetRecording(riSub->Recording());
           }
        }
     // no state change here, this report goes upstream!
     }
  else if (state == osUserRecEmpty) {
     // a subfolder became empty, so let's go back up
     CloseSubMenu(false); // this is the now empty submenu
     cOsdMenu::Del(Current()); // the menu entry of the now empty subfolder
     Set(); // in case a recording was moved into a new subfolder of this folder
     if (!Count())
        return state;
     Display();
     state = osContinue;
     }
  if (hadcutterthread) {
     if (!MoveCutterThread.Working())
        hadcutterthread = false;
//     if (!(Key == kNone))
//        dsyslog ("%s %s %d Key = %i\n", __FILE__, __func__,  __LINE__, Key);
     Set(true);
     }
  if (!HasSubMenu()) {
     Set(true);
     if (Key != kNone)
        SetHelpKeys();
     }
  return state;
}
