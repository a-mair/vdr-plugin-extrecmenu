/*
 * See the README file for copyright information and how to reach the author.
 */

#include <langinfo.h>
#include <string>
#include <fstream>
#include <iostream>
#include <vdr/plugin.h>
#include <vdr/videodir.h>
#include <vdr/recording.h>
#include <vdr/cutter.h>
#include "tools.h"
#include "mymenusetup.h"

using namespace std;
extern bool VfatFileSytem;

#define CONFIGFILE "/extrecmenu.sort.conf"
#define BUFFERSIZE 20972 // (2 * 1024 * 1024) / 100

WorkerThread *MoveCutterThread;

string myStrEscape(string S, const char *Chars)
{
  int i = 0;
  while (Chars[i] != 0) {
     string::size_type j = 0;
     while ((j = S.find(Chars[i], j)) != string::npos) {
        S.insert(j, 1, '\\');
        j += 2;
        }
     i++;
     }
  return S;
}

string myStrReplace(string S, char C1, const char* C2)
{
  string::size_type i = 0;
  while ((i = S.find(C1, i)) != string::npos) {
     S.replace(i, 1, C2);
     i++;
     }
  return S;
}

// --- MoveRename -------------------------------------------------------------
// creates the necassery directories and renames the given old name to the new name
bool MoveRename(const char *OldName, const char *NewName, const cRecording *Recording, bool Move)
{
  char *buf = NULL;
  cStateKey StateKey;
  bool Modified = false;

  if (!strcmp(OldName, NewName))
     return true;
  if (Recording) {
     cRecordings *Recordings = cRecordings::GetRecordingsWrite(StateKey);
     isyslog("[extrecmenu] moving %s to %s", OldName, NewName);
     if (!MakeDirs(NewName, true)) {
        Skins.Message(mtError,tr("Creating directories failed!"));
        StateKey.Remove(Modified);
        return false;
        }
     if (rename(OldName, NewName) == -1) {
        remove(NewName); // remove created directory
        Modified = true;
        Skins.Message(mtError, tr("Rename/Move failed!"));
        esyslog("[extrecmenu] MoveRename() - rename() - %s", strerror(errno));
        StateKey.Remove(Modified);
	return false;
        }
     Modified = true;
     Recordings->DelByName(OldName);
     Recordings->AddByName(NewName);
     StateKey.Remove(Modified);

    // set user command for '-r'-option of VDR
     if (-1 != asprintf(&buf, "%s \"%s\"", Move ? "move" : "rename", *strescape(OldName, "'\\\"$"))) {
        cRecordingUserCommand::InvokeCommand(buf, NewName);
        free(buf);
        }
     buf = NULL;
     }
  else {
     // is the new path within the old?
     if (-1 != asprintf(&buf, "%s/", OldName)) { // we have to append a / to make sure that we search for a directory
        if (!strncmp(buf, NewName, strlen(buf))) {
           Skins.Message(mtError, tr("Moving into own sub-directory not allowed!"));
           free(buf);
           return false;
           }
        free(buf);
        }
     buf = NULL;

     dsyslog("[extrecmenu] MoveRename Directory 1");
     myRecList *list = new myRecList();
     {
     LOCK_RECORDINGS_READ
     for (const cRecording *recording = Recordings->First(); recording; recording = Recordings->Next(recording))
        list->Add(new myRecListItem(recording));
     }
     myRecListItem *item = list->First();
     while (item) {
        if (!strncmp(OldName, item->recording->FileName(), strlen(OldName))) {
        buf = strdup(OldName + strlen(cVideoDirectory::Name()) + 1);
           if (buf) {
              buf = ExchangeChars(buf, false);
              if (strcmp(item->recording->Name(), buf)) {
                 free(buf);
                 if (-1 != asprintf(&buf, "%s%s", NewName, item->recording->FileName() + strlen(OldName))) {
                    if (!MakeDirs(buf, true)) {
                       Skins.Message(mtError,tr("Creating directories failed!"));
                       free(buf);
                       delete list;
                       return false;
                       }
                    if (MoveRename(item->recording->FileName(), buf, item->recording, Move) == false) {
                       free(buf);
                       delete list;
                       return false;
                       }
                    dsyslog("[extrecmenu] MoveRename Directory x OK");
                    }
                 buf = NULL;
                 }
              free (buf);
              }
           }
        item = list->Next(item);
        }
     delete list;
     dsyslog("[extrecmenu] MoveRename Directory all OK");
     }
  dsyslog("[extrecmenu] MoveRename Ende");
  return true;
}

// --- myRecListItem ----------------------------------------------------------
bool myRecListItem::SortByName = false;

myRecListItem::myRecListItem(const cRecording *Recording)
{
  recording = (cRecording *)Recording;
  filename = strdup(recording->FileName());
  sortBufferName = sortBufferTime = NULL;
}

myRecListItem::~myRecListItem()
{
  free(sortBufferName);
  free(sortBufferTime);
  free(filename);
}

char *myRecListItem::StripEpisodeName(char *s)
{
  char *t = s, *s1 = NULL, *s2 = NULL;
  while (*t) {
     if (*t == '/') {
        if (s1) {
           if (s2)
              s1 = s2;
           s2 = t;
           }
        else
           s1 = t;
        }
     t++;
     }
  if (s1 && s2) {
     // To have folders sorted before plain recordings, the '/' s1 points to
     // is replaced by the character '1'. All other slashes will be replaced
     // by '0' in SortName() (see below), which will result in the desired
     // sequence:
     *s1 = mysetup.DescendSorting ? '0' : '1';
     if (!SortByName) {
        s1++;
        memmove(s1, s2, t - s2 + 1);
        }
     }
  return s;
}

char *myRecListItem::SortName(void) const
{
  char **sb = SortByName ? &sortBufferName : &sortBufferTime;
  if (!*sb) {
     char *s = StripEpisodeName(strdup(recording->FileName() + strlen(cVideoDirectory::Name())));
     strreplace(s, '/', mysetup.DescendSorting ? '1' : '0'); // some locales ignore '/' when sorting
     int l = strxfrm(NULL, s, 0) + 1;
     *sb = MALLOC(char,l);
     strxfrm(*sb, s, l);
     free(s);
     }
  return *sb;
}

int myRecListItem::Compare(const cListObject &ListObject)const
{
  myRecListItem *r = (myRecListItem*)&ListObject;

  if (mysetup.DescendSorting)
     return strcasecmp(r->SortName(), SortName());
  else
     return strcasecmp(SortName(), r->SortName());
}

// --- myRecList --------------------------------------------------------------
void myRecList::Sort(bool SortByName)
{
 myRecListItem::SortByName=SortByName;
 cListBase::Sort();
}

// --- WorkerThread -----------------------------------------------------------
WorkerThread::WorkerThread():cThread("[extrecmenu] workerthread")
{
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
  cancelmove = cancelcut = false;
  CutterQueue = new CutterList();
  MoveBetweenFileSystemsList = new MoveList();

//  Start();
}

WorkerThread::~WorkerThread()
{
  Cancel(3);

  delete CutterQueue;
  delete MoveBetweenFileSystemsList;
  dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
}

const char *WorkerThread::Working()
{
  if(CutterQueue->First() != NULL)
    return tr("Cutter queue not empty");

  if(MoveBetweenFileSystemsList->First() != NULL)
    return tr("Move recordings in progress");

  return NULL;
}

void WorkerThread::Action()
{
  CutterListItem *cutteritem = NULL;
  MoveListItem *moveitem = NULL;
  bool cutEnd = moveEnd = false;

  SetPriority(19);
  SetIOPriority(7);

  while(Running()) {
    if ((cutteritem = CutterQueue->First()) != NULL) {
      cutteritem->SetCutInProgress();

      if (!CutRecording(cutteritem->FileName().c_str()))
        Skins.QueueMessage(mtError, tr("Can't start editing process!"));
      CutterQueue->Del(cutteritem);
      }
    else
      cutEnd = true;

    if ((moveitem = MoveBetweenFileSystemsList->First()) != NULL) {
       moveitem->SetMoveInProgress();
       if (Move(moveitem->From(), moveitem->To()))
          MoveBetweenFileSystemsList->Del(moveitem);
       else
          // error occured -> empty move queue
          MoveBetweenFileSystemsList->Clear();
      }
    else
      moveEnd = true;

    if (cutEnd && moveEnd) {
      LOCK_RECORDINGS_WRITE; // to trigger a state change
      Recordings->TouchUpdate();
//      Cancel(3);
      dsyslog ("%s %s %d\n", __FILE__, __func__,  __LINE__);
      break;
      }

    sleep(1);
    }
}

void WorkerThread::AddToCutterQueue(std::string Path)
{
  CutterQueue->Add(new CutterListItem(Path));
  Start();
}

bool WorkerThread::IsCutting(string Path)
{
  for (CutterListItem *item = CutterQueue->First(); item; item = CutterQueue->Next(item)) {
     if (Path == item->FileName() || Path == item->NewFileName())
        return true;
     }
  return false;
}

void WorkerThread::CancelCut(string Path)
{
  for (CutterListItem *item = CutterQueue->First(); item; item = CutterQueue->Next(item)) {
     if (item->FileName() == Path || item->NewFileName() == Path) {
        if (item->GetCutInProgress())
           cancelcut = true;
        else
           CutterQueue->Del(item);

        return;
        }
  }
}

bool WorkerThread::IsMoving(string Path)
{
  for (MoveListItem *item = MoveBetweenFileSystemsList->First(); item; item = MoveBetweenFileSystemsList->Next(item)) {
     if (Path == item->From() && !item->GetMoveCanceled())
        return true;
     }
  return false;
}

void WorkerThread::CancelMove(string Path)
{
  for (MoveListItem *item = MoveBetweenFileSystemsList->First(); item; item = MoveBetweenFileSystemsList->Next(item)) {
     if (Path == item->From()) {
        if (item->GetMoveInProgress()) {
           cancelmove = true;
           item->SetMoveCanceled();
           }
        else
           MoveBetweenFileSystemsList->Del(item);
        return;
        }
     }
}

void WorkerThread::AddToMoveList(string From, string To)
{
  MoveBetweenFileSystemsList->Add(new MoveListItem(From, To));
  Start();
}

bool WorkerThread::Move(string From,string To)
{
  if (!MakeDirs(To.c_str(), true)) {
     Skins.QueueMessage(mtError, tr("Creating directories failed!"));
     return false;
     }
  isyslog("[extrecmenu] moving '%s' to '%s'", From.c_str(), To.c_str());
  DIR *dir = NULL;
  struct dirent *entry;
  int infile = -1, outfile = -1;
  if ((dir = opendir(From.c_str())) != NULL) {
     bool ok = true;
     // copy each file in this dir, except sub-dirs
     while ((entry =readdir(dir)) != NULL) {
        string from, to;
        from = From + "/" + entry->d_name;
        to = To + "/" + entry->d_name;
        AssertFreeDiskSpace(-1);
        struct stat st;
        if (stat(from.c_str(), &st) == 0) {
           if (S_ISREG(st.st_mode)) {
              isyslog("[extrecmenu] moving '%s'", entry->d_name);
              ssize_t sz, sz_read = 1, sz_write;
              if (stat(from.c_str(), &st) == 0 && (infile = open(from.c_str(), O_RDONLY)) != -1 && (outfile = open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL, st.st_mode)) != -1) {
                 char buf[BUFFERSIZE];
                 while (sz_read > 0 && (sz_read = read(infile, buf, BUFFERSIZE)) > 0) {
                    AssertFreeDiskSpace(-1);
                    sz_write = 0;
                    do {
                       if (cancelmove || !Running()) {
                          cancelmove = false;
                          close(infile);
                          close(outfile);
                          closedir(dir);
                          isyslog("[extrecmenu] moving canceled");
                          cVideoDirectory::RemoveVideoFile(To.c_str());
                          return true;
                          }
                       if ((sz = write(outfile, buf + sz_write, sz_read-sz_write)) < 0) {
                          close(infile);
                          close(outfile);
                          closedir(dir);
                          Skins.Message(mtError, tr("Rename/Move failed!"));
                          esyslog("[extrecmenu] WorkerThread::Move() - write() - %s", strerror(errno));
                          return false;
                          }
                       sz_write += sz;
                       }
                       while (sz_write < sz_read);
                    if (mysetup.LimitBandwidth)
                       usleep(100);
                    }
                 close(infile);
                 close(outfile);
                 }
              else {
                 ok = false;
                 break;
                 }
              }
           }
        else {
           ok = false;
           break;
           }
        }
     if (ok) {
        closedir(dir);
        LOCK_RECORDINGS_WRITE
        cRecording rec(From.c_str());
        rec.Delete();
        Recordings->DelByName(From.c_str());
        Recordings->AddByName(To.c_str());
        string cmdstring = "move \"";
        cmdstring += myStrEscape(From, "'\\\"$");
        cmdstring += "\"";
        cRecordingUserCommand::InvokeCommand(cmdstring.c_str(), To.c_str());
        Recordings->TouchUpdate();
        return true;
        }
     }
  if (dir)
     closedir(dir);
  if (infile != -1)
     close(infile);
  if (outfile != -1)
     close(outfile);
  Skins.QueueMessage(mtError, tr("Rename/Move failed!"));
  esyslog("[extrecmenu] WorkerThread::Move() - %s", strerror(errno));
  return false;
}

// --- Icons ------------------------------------------------------------------
bool Icons::IsUTF8 = false;

void Icons::InitCharSet()
{
  // Taken from VDR's vdr.c
  char *CodeSet = NULL;
  if (setlocale(LC_CTYPE, ""))
     CodeSet = nl_langinfo(CODESET);
  else {
     char *LangEnv = getenv("LANG"); // last resort in case locale stuff isn't installed
     if (LangEnv) {
        CodeSet = strchr(LangEnv, '.');
        if (CodeSet)
           CodeSet++; // skip the dot
        }
     }
  if (CodeSet && strcasestr(CodeSet, "UTF-8") != 0)
     IsUTF8 = true;
}
