/*
 * myundelete.c: Undelete for the Video Disk Recorder
 *
 * See the README file for copyright information and how to reach the author.
 *
 * $Id$
 */

//
// Menu
//

#include <string>
#include <iomanip>
#include <vdr/interface.h>
#include <vdr/menu.h>
#include <vdr/menuitems.h>
#include <vdr/recording.h>
#include <vdr/videodir.h>
#include <typeinfo>
#include "mymenurecordings.h"
#include "mymenusetup.h"
#include "myundelete.h"
#include "tools.h"

#define RECEXT       ".rec"
#define DELEXT       ".del"

using namespace std;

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

// --- myMenuUndeleteRecordingItem --------------------------------------------------------

myMenuUndeleteRecordingItem::myMenuUndeleteRecordingItem(cRecording *Recording, int Level)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  recording = Recording;
  level = Level;
  name = NULL;
  filename = strdup(Recording->FileName());
  totalEntries = newEntries = 0;
  SetText(Recording->Title('\t', true, Level));
  if ((*Text() == '\t')) {
    name = strdup(Text() + 2); // 'Text() + 2' to skip the two '\t'
  }
}

myMenuUndeleteRecordingItem::~myMenuUndeleteRecordingItem()
{
  free(filename);
  free(name);
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}

void myMenuUndeleteRecordingItem::IncrementCounter(bool New)
{
  totalEntries++;
  if (New)
     newEntries++;

  ostringstream entries;
  entries << setw(mysetup.RecsPerDir + 1) << totalEntries;

  if (mysetup.ShowNewRecs) {
     SetText(cString::sprintf("%s\t%s\t(%d)\t\t\t%s",
                            Icons::Directory(),
                            // replace leading spaces with fixed blank (right align)
                            myStrReplace(entries.str(), ' ', Icons::FixedBlank()).c_str(),
                            newEntries,
                            name));
     }
  else {
     SetText(cString::sprintf("%s\t%s\t\t\t\t%s",
                            Icons::Directory(),
                            // replace leading spaces with fixed blank (right align)
                            myStrReplace(entries.str(), ' ', Icons::FixedBlank()).c_str(),
                            name));
     }
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}
/*
void myMenuUndeleteRecordingItem::IncrementCounter(bool New)
{ 
  totalEntries++;
  if (New)
     newEntries++;
  SetText(cString::sprintf("%d\t\t%d\t%s", totalEntries, newEntries, name));
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}
*/

// --- myMenuUndeleteRecordings --------------------------------------------------------

cString myMenuUndeleteRecordings::path;
cString myMenuUndeleteRecordings::fileName;

myMenuUndeleteRecordings::myMenuUndeleteRecordings(const char *Base, int Level, bool OpenSubMenus, const cRecordingFilter *Filter)
:cOsdMenu(Base ? Base : tr("Deleted Recordings"))
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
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
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}

void myMenuUndeleteRecordings::SetHelpKeys(void)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  int NewHelpKeys = 0;
  if (myMenuUndeleteRecordingItem *ri = (myMenuUndeleteRecordingItem *)Get(Current())) {
     if (ri->IsDirectory())
        NewHelpKeys = 1;
     else
        NewHelpKeys = 2;
     }
  switch (NewHelpKeys) {
    case 0: SetHelp(NULL); break;
    case 1: SetHelp(tr("Button$Open")); break;
    case 2: SetHelp(NULL, tr("Button$Undelete"), tr("Button$Destroy"),  tr("Button$Info"));
  }
}

void myMenuUndeleteRecordings::Set(bool Refresh)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  if (cRecordings::GetDeletedRecordingsRead(recordingsStateKey)) {
     recordingsStateKey.Remove();
     const char *CurrentRecording = *fileName;
     cRecordings *DeletedRecordings = cRecordings::GetDeletedRecordingsWrite(recordingsStateKey); // write access is necessary for sorting!
     myMenuUndeleteRecordingItem *LastItem = NULL;
     Clear();
     DeletedRecordings->Sort();
     for (cRecording *recording = DeletedRecordings->First(); recording; recording = DeletedRecordings->Next(recording)) { 
        if ((!filter || filter->Filter(recording)) && (!base || (strstr(recording->Name(), base) == recording->Name() && recording->Name()[strlen(base)] == FOLDERDELIMCHAR))) {
           myMenuUndeleteRecordingItem *Item = new myMenuUndeleteRecordingItem(recording, level);
           myMenuUndeleteRecordingItem *LastDir = NULL;
           if (Item->IsDirectory()) {
              // Sorting may ignore non-alphanumeric characters, so we need to explicitly handle directories in case they only differ in such characters:
              for (myMenuUndeleteRecordingItem *p = LastItem; p; p = dynamic_cast<myMenuUndeleteRecordingItem *>(p->Prev())) {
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
     if (Refresh)
        Display();
     dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
     }
}

cString myMenuUndeleteRecordings::DirectoryName(void)
{
  cString d(cVideoDirectory::Name());
  if (base) {
     char *s = ExchangeChars(strdup(base), true);
     d = AddDirectory(d, s);
     free(s);
     }
  return d;
}

bool myMenuUndeleteRecordings::Open(bool OpenSubMenus)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  myMenuUndeleteRecordingItem *ri = (myMenuUndeleteRecordingItem *)Get(Current());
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
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  if (myMenuUndeleteRecordingItem *ri = (myMenuUndeleteRecordingItem *)Get(Current())) {
     if (ri->IsDirectory())
        return osContinue;
     else
        return AddSubMenu(new myMenuRecording(ri->Recording(), false, true));
     }
  return osContinue;
}

eOSState myMenuUndeleteRecordings::Undelete(void)
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  if (myMenuUndeleteRecordingItem *ri = (myMenuUndeleteRecordingItem *)Get(Current())) {
     if (ri->IsDirectory())
        return osContinue;
     else {
        if (Interface->Confirm(tr("Restore recording?"))) {
           cRecording *recording = ri->Recording();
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
                    return osBack;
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
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  if (HasSubMenu() || Count() == 0)
     return osContinue;
  if (myMenuUndeleteRecordingItem *ri = (myMenuUndeleteRecordingItem *)Get(Current())) {
     if (ri->IsDirectory())
        return osContinue;
     else {
        if (Interface->Confirm(tr("Delete recording?"))) {
           cRecording *recording = ri->Recording();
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
                    return osBack;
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
  bool HadSubMenu = HasSubMenu();
  eOSState state = cOsdMenu::ProcessKey(Key);

  if (state == osUnknown) {
     switch (Key) {
       case kOk:
       case kRed:    Open();
                     return osContinue;
       case kGreen:  return Undelete();
       case kYellow: return Remove();
       case kBlue:   return Info();
       default: break;
       }
     }
  if ((Key == kYellow || Key == kGreen) && HadSubMenu && !HasSubMenu()) {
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
