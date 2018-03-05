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

#define osUserRecRenamed osUser1
#define osUserRecMoved   osUser2
#define osUserRecRemoved osUser3
#define osUserRecEmpty   osUser4

using namespace std;
/*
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
  myMenuMoveRecordingItem(const cRecording *Recording, int Level);
  int Level() {return level;}
  void SetLevel(int Level) {level = Level;}
};

myMenuMoveRecordingItem::myMenuMoveRecordingItem(const char *Title, int Level)
{
  level = Level;
  title = strdup(Title);
  SetText(title);
}

myMenuMoveRecordingItem::myMenuMoveRecordingItem(const cRecording *Recording, int Level)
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
 dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
 dirbase = DirBase ? strdup(DirBase) : NULL;
 dirname = DirName ? strdup(DirName) : NULL;
 strn0cpy(newname, "", sizeof(newname));
 recording = Recording;
 base = Base ? strdup(Base) : NULL;
 level = Level;
 filter = NULL;
 Set();
 SetHelp(tr("Button$Cancel"), NULL, tr("Button$Create"), tr("Button$Move"));
 dsyslog ("%s %s %d folder = %s\n", __FILE__, __func__,  __LINE__, dirbase);
 dsyslog ("%s %s %d name = %s\n", __FILE__, __func__,  __LINE__, dirname);
 dsyslog ("%s %s %d base = %s\n", __FILE__, __func__,  __LINE__, base);
 dsyslog ("%s %s %d level = %i\n", __FILE__, __func__,  __LINE__, level);
}

myMenuMoveRecording::~myMenuMoveRecording()
{
 free(base);
 free(dirbase);
 free(dirname);
 dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}

void myMenuMoveRecording::Set()
{
  if (level == 0)
    Add(new myMenuMoveRecordingItem(tr("[base dir]"), 0));
  LOCK_RECORDINGS_WRITE
  Recordings->Sort();
  char *lastitemtext = NULL;
  myMenuMoveRecordingItem *lastitem = NULL;
  for (const cRecording *Recording = Recordings->First(); Recording; Recording = Recordings->Next(Recording)) {
     if ((!filter || filter->Filter(Recording)) && (!base || (strstr(Recording->Name(), base) == Recording->Name() && Recording->Name()[strlen(base)] == FOLDERDELIMCHAR))) {
        myMenuMoveRecordingItem *item = new myMenuMoveRecordingItem(Recording, level);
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
  myMenuMoveRecordingItem *ri = (myMenuMoveRecordingItem*)Get(Current());
  if (ri && ri->Level() > level) {
     const char *t = ri->Text();
     cString buffer;
     if (base) {
        buffer = cString::sprintf("%s%c%s", base, FOLDERDELIMCHAR, t);
        t = buffer;
        }
     return AddSubMenu(new myMenuMoveRecording(recording, dirbase, dirname, t, level+1));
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
             state = osUserRecMoved;
//             state = osBack;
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
                   MoveCutterThread.AddToMoveList(oldname, newname);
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
                   LOCK_RECORDINGS_READ
                   for (const cRecording *rec = Recordings->First(); rec; rec = Recordings->Next(rec)) {
                      if (!strncmp(oldname, rec->FileName(), strlen(oldname)))
                         recmb += DirSizeMB(rec->FileName());
                      }

                   if (freemb-recmb > 0  || Interface->Confirm(tr("Target filesystem filled - try anyway?"))) {
                      for (const cRecording *rec = Recordings->First(); rec; rec = Recordings->Next(rec)) {
                         if (!strncmp(oldname, rec->FileName(), strlen(oldname))) {
                            char *_buf = ExchangeChars(strdup(oldname+strlen(cVideoDirectory::Name()) + 1), false);
                            if (strcmp(rec->Name(), _buf)) {
                               free(_buf);
                               if (-1 == asprintf(&_buf, "%s%s", newname, rec->FileName()+strlen(oldname)))
                                  _buf = NULL;
                               if (_buf) {
                                  MoveCutterThread.AddToMoveList(rec->FileName(), _buf);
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
}*/
