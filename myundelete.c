/*
 * undelete.c: A plugin for the Video Disk Recorder
 *
 * See the README file for copyright information and how to reach the author.
 *
 * $Id$
 */

//
// Menu
//

#include <assert.h>
#include <string>

#include <vdr/menu.h>
#include <vdr/interface.h>
#include <vdr/menuitems.h>
#include <vdr/recording.h>
#include <vdr/videodir.h>
#include <typeinfo>
#include "mymenurecordings.h"
#include "myundelete.h"

#define RECEXT       ".rec"
#define DELEXT       ".del"

static bool UndeleteRecording(cRecording *Recording)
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
     result = cVideoDirectory::RenameVideoFile(Recording->FileName(), NewName);
     }
  return result;
}

// --- myMenuRecordingUndeleteItem --------------------------------------------------------

#if VDRVERSNUM >= 20301
myMenuRecordingUndeleteItem::myMenuRecordingUndeleteItem(cRecording *Recording, int Level)
#else
myMenuRecordingUndeleteItem::myMenuRecordingUndeleteItem(cRecording *Recording, int Level)
#endif
{
  recording = Recording;
  level = Level;
  name = NULL;
  namen = NULL;
  filename = strdup(Recording->FileName());
  totalEntries = newEntries = 0;
  SetText(Recording->Title('\t', true, Level));
  if ((*Text() == '\t')) {
    name = strdup(Text() + 2); // 'Text() + 2' to skip the two '\t'
    namen = strdup(name);
  }
  else
    namen = strdup(Recording->Name());
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}

myMenuRecordingUndeleteItem::~myMenuRecordingUndeleteItem()
{
  free(filename);
  free(name);
  free(namen);
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}

void myMenuRecordingUndeleteItem::IncrementCounter(bool New)
{ 
  totalEntries++;
  if (New)
     newEntries++;
  SetText(cString::sprintf("%d\t\t%d\t%s", totalEntries, newEntries, name));
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}

// --- myMenuRecordingsUndelete --------------------------------------------------------

cString myMenuRecordingsUndelete::path;
cString myMenuRecordingsUndelete::fileName;

myMenuRecordingsUndelete::myMenuRecordingsUndelete(const char *Base, int Level, bool OpenSubMenus, const cRecordingFilter *Filter)
:cOsdMenu(Base ? Base : tr("Deleted Recordings"), 9, 6, 6)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  SetMenuCategory(mcRecording);
  base = Base ? strdup(Base) : NULL;
  level = Setup.RecordingDirs ? Level : -1;
  filter = Filter;
#if VDRVERSNUM < 20300
  Recordings.StateChanged(recordingsState); // just to get the current state
#endif
  helpKeys = -1;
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

myMenuRecordingsUndelete::~myMenuRecordingsUndelete()
{
#if VDRVERSNUM >= 20301
//  LOCK_DELETEDRECORDINGS_WRITE;
//  DeletedRecordings->Clear();
//  LOCK_RECORDINGS_WRITE;
//  Recordings->Update();
#else
//  DeletedRecordings.Clear();
//  Recordings.Update();
#endif
  free(base);
  helpKeys = -1;
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}

void myMenuRecordingsUndelete::SetHelpKeys(void)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  myMenuRecordingUndeleteItem *ri = (myMenuRecordingUndeleteItem *)Get(Current());
  int NewHelpKeys = 0;
  if (ri) {
     if (ri->IsDirectory())
        NewHelpKeys = 1;
     else
        NewHelpKeys = 2;
     }
  switch (NewHelpKeys) {
    case 0: SetHelp(NULL); break;
    case 1: SetHelp(tr("Button$Open")); break;
    case 2: SetHelp(tr("Button$Undelete"), NULL, tr("Button$Destroy"),  tr("Button$Info"));
  }
}

void myMenuRecordingsUndelete::Set(bool Refresh)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  const char *CurrentRecording = *fileName;
  myMenuRecordingUndeleteItem *LastItem = NULL;
#if VDRVERSNUM >= 20301
  if (cRecordings::GetDeletedRecordingsRead(recordingsStateKey))
     recordingsStateKey.Remove();
  cRecordings *pDeletedRecordings = cRecordings::GetDeletedRecordingsWrite(recordingsStateKey); // write access is necessary for sorting!
  if (!pDeletedRecordings) {
     return;
     }
  cRecordings& DeletedRecordings = *pDeletedRecordings;
#else
  cThreadLock RecordingsLock(&DeletedRecordings);
#endif
  Clear();
  DeletedRecordings.Sort();
  for (cRecording *recording = DeletedRecordings.First(); recording; recording = DeletedRecordings.Next(recording)) { 
     if ((!filter || filter->Filter(recording)) && (!base || (strstr(recording->Name(), base) == recording->Name() && recording->Name()[strlen(base)] == FOLDERDELIMCHAR))) {
        myMenuRecordingUndeleteItem *Item = new myMenuRecordingUndeleteItem(recording, level);
        myMenuRecordingUndeleteItem *LastDir = NULL;
        if (Item->IsDirectory()) {
           // Sorting may ignore non-alphanumeric characters, so we need to explicitly handle directories in case they only differ in such characters:
           for (myMenuRecordingUndeleteItem *p = LastItem; p; p = dynamic_cast<myMenuRecordingUndeleteItem *>(p->Prev())) {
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
#if VDRVERSNUM >= 20301
     recordingsStateKey.Remove(false);
#endif
     if (Refresh)
        Display();
     dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}

cString myMenuRecordingsUndelete::DirectoryName(void)
{
  cString d(cVideoDirectory::Name());
  if (base) {
     char *s = ExchangeChars(strdup(base), true);
     d = AddDirectory(d, s);
     free(s);
     }
  return d;
}

bool myMenuRecordingsUndelete::Open(bool OpenSubMenus)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  myMenuRecordingUndeleteItem *ri = (myMenuRecordingUndeleteItem *)Get(Current());
  if (ri && ri->IsDirectory() && (!*path || strcountchr(path, FOLDERDELIMCHAR) > 0)) {
     const char *t = ri->Name();
     cString buffer;
     if (base) {
        buffer = cString::sprintf("%s%c%s", base, FOLDERDELIMCHAR, t);
        t = buffer;
        }
     AddSubMenu(new myMenuRecordingsUndelete(t, level + 1, OpenSubMenus, filter));
     return true;
     }
  return false;
}

eOSState myMenuRecordingsUndelete::Info(void)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  if (myMenuRecordingUndeleteItem *ri = (myMenuRecordingUndeleteItem *)Get(Current())) {
     if (ri->IsDirectory())
        return osContinue;
     else
        return AddSubMenu(new myMenuRecording(ri->Recording(), false, true));
     }
  return osContinue;
}

eOSState myMenuRecordingsUndelete::Undelete(void)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  myMenuRecordingUndeleteItem *ri = (myMenuRecordingUndeleteItem *)Get(Current());
  if (ri) {
     if (ri->IsDirectory()) {
        Open();
        return osContinue;
     }
  }
  if (HasSubMenu() || Count() == 0)
     return osContinue;

  if (ri && !ri->IsDirectory()) {
     if (Interface->Confirm(tr("Restore recording?"))) {
        cRecording *recording = ri->Recording();
        if (recording) {
           if (UndeleteRecording(recording)) {
              cOsdMenu::Del(Current());
#if VDRVERSNUM >= 20301
              if (cRecordings *DeletedRecordings = cRecordings::GetDeletedRecordingsWrite(recordingsStateKey)) { // write access is necessary for sorting!
                 DeletedRecordings->Del(recording);
                 recordingsStateKey.Remove(true);
//                 cRecordings::TouchUpdate();
                 cRecordings::Update();
                 }
              else
                 Skins.Message(mtError, tr("Error while removing recording!"));
#else
        cRecording *recording = ri->Recording();
        if (recording) {
           if (UndeleteRecording(recording)) {
              cOsdMenu::Del(Current());
              DeletedRecordings.Del(recording);
              Recordings.ChangeState();
              Recordings.TouchUpdate();
              Recordings.Update();
#endif
              Display();
              if (!Count())
                 return osBack;
              }
           else
              Skins.Message(mtError, tr("Error while restoring recording!"));
           }
        }
     }
  return osContinue;
}

eOSState myMenuRecordingsUndelete::Remove(void)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  myMenuRecordingUndeleteItem *ri = (myMenuRecordingUndeleteItem *)Get(Current());
  if (ri && !ri->IsDirectory()) {
     if (Interface->Confirm(tr("Delete recording?"))) {
        cRecording *recording = ri->Recording();
        if (recording) {
           if (recording->Remove()) {
              cOsdMenu::Del(Current());
#if VDRVERSNUM >= 20301
              if (cRecordings *DeletedRecordings = cRecordings::GetDeletedRecordingsWrite(recordingsStateKey)) { // write access is necessary for sorting!
                 DeletedRecordings->Del(recording);
                 recordingsStateKey.Remove(true);
                 }
              else
                 Skins.Message(mtError, tr("Error while removing recording!"));
#else
              DeletedRecordings.Del(recording);
#endif
              Display();
              if (!Count())
                 return osBack;
              }
           else
              Skins.Message(mtError, tr("Error while removing recording!"));
           }
        }
     }
  return osContinue;
}

eOSState myMenuRecordingsUndelete::ProcessKey(eKeys Key)
{
  bool HadSubMenu = HasSubMenu();
  eOSState state = cOsdMenu::ProcessKey(Key);

  if (state == osUnknown) {
     switch (Key) {
       case kOk:     {
                       myMenuRecordingUndeleteItem *ri = (myMenuRecordingUndeleteItem *)Get(Current());
		       if(ri->IsDirectory()) {
			 Open();
			 return osContinue;
		       }
		       break;
                     }
       case kRed:    return Undelete();
       case kYellow: return Remove();
       case kBlue:   return Info();
       default: break;
       }
     }
  if ((Key == kYellow || Key == kRed) && HadSubMenu && !HasSubMenu()) {
     // the last recording in a subdirectory was deleted, so let's go back up
     cOsdMenu::Del(Current());
     if (!Count())
        return osBack;
     Display();
     }
  if (!HasSubMenu() && Key != kNone)
     SetHelpKeys();
  return state;
}
