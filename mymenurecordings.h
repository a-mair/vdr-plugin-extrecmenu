// --- myMenuRecordingsItem ---------------------------------------------------
class myMenuRecordingsItem : public cOsdItem {
private:
#if VDRVERSNUM >= 10733
#if VDRVERSNUM >= 20301
  const cRecording *recording_copy;
  const cRecording *recording;
#else
  cRecording *recording_copy;
  cRecording *recording;
#endif
#endif
  bool dirismoving;
  bool isdvd;
  bool ishdd;
  bool isPesRecording;
  int level, isdirectory;
  int totalentries, newentries;
  char *title;
  char *name;
  const char *filename;
  std::string uniqid; // this is the unique name that identifies a recording
public:
#if VDRVERSNUM >= 20301
  myMenuRecordingsItem(const cRecording *Recording, int Level);
#else
  myMenuRecordingsItem(cRecording *Recording, int Level);
#endif
  ~myMenuRecordingsItem();
#if VDRVERSNUM >= 10733
  inline void rec_copy(void);
#endif
  void IncrementCounter(bool New);
  const char *Name() { return name; }
  const char *FileName() { return filename; }
  int Level(void) { return level; }
  const cRecording *Recording(void) { return recording; }
  bool IsDirectory(void) { return name != NULL; }
  void SetRecording(const cRecording *Recording) { recording = Recording; }
  bool IsPesRecording(void) const { return isPesRecording; }
  bool IsDVD() {return isdvd;}
  bool IsHDD() {return ishdd;}
  void SetDirIsMoving(bool moving) { dirismoving = moving; }
  bool GetDirIsMoving() {return dirismoving; }
  const char *UniqID() {return uniqid.length() ? uniqid.c_str() : ""; }
#if VDRVERSNUM >= 10733
  virtual void SetMenuItem(cSkinDisplayMenu *DisplayMenu, int Index, bool Current, bool Selectable);
#endif
};

// --- myMenuRecordings -------------------------------------------------------
class myMenuRecordings:public cOsdMenu
{
 private:
  bool edit;
  static bool wasdvd;
  static bool washdd;
  static bool golastreplayed;
  static dev_t fsid;
  static time_t lastDiskSpaceCheck;
  static int lastFreeMB;
#if VDRVERSNUM >= 20301
  cStateKey recordingsStateKey;
  const cRecordingFilter *filter;
  static cString path;
  static cString fileName;
#else
  int recordingsstate;
#endif
  char *base;
  int level;
  int helpkeys;
  void Set(bool Refresh=false);
  bool Open(bool OpenSubMenus = false);
  void SetHelpKeys(void);
  void Title();
  cRecording *GetRecording(myMenuRecordingsItem *Item);
  eOSState Play(void);
  eOSState Rewind(void);
  eOSState Delete(void);
  eOSState Rename(void);
  eOSState MoveRec(void);
  eOSState Info(void);
  eOSState Details(void);
  eOSState Commands(eKeys Key=kNone);
  eOSState ChangeSorting(void);
  eOSState Yellow(void);
  int FreeMB();
 public:
  myMenuRecordings(const char *Base = NULL, int Level = 0, bool OpenSubMenus = false, const cRecordingFilter *Filter = NULL);
  ~myMenuRecordings();
  virtual eOSState ProcessKey(eKeys Key);
  static void SetPath(const char *Path);
  static void SetRecording(const char *FileName);
#ifdef USE_GRAPHTFT
  virtual const char* MenuKind(){return"MenuExtRecordings";}
#endif
  void ForceFreeMbUpdate(){lastDiskSpaceCheck=0;};
};

// --- myMenuRenameRecording --------------------------------------------------
class myMenuRenameRecording:public cOsdMenu
{
 private:
  bool isdir;
  char *dirbase,*dirname;
  char name[MaxFileName];
  char path[MaxFileName];
  const cRecording *recording;
  myMenuRecordings *menurecordings;
 public:
  myMenuRenameRecording(const cRecording *Recording, const char *DirBase, const char *DirName);
  ~myMenuRenameRecording();
  virtual eOSState ProcessKey(eKeys Key);
};

// --- myMenuMoveRecording ----------------------------------------------------
class myMenuMoveRecording:public cOsdMenu
{
 private:
  int level;
  char *base;
  char *dirbase, *dirname;
  const cRecording *recording;
  myMenuRecordings *menurecordings;
  void Set();
  eOSState Open();
  eOSState MoveRec();
  eOSState Create();
 public:
  myMenuMoveRecording(const cRecording *Recording, const char *DirBase, const char *DirName, const char *Base=NULL, int Level=0);
  ~myMenuMoveRecording();
  virtual eOSState ProcessKey(eKeys Key);
  static bool clearall;
};

// --- myMenuRecordingDetails -------------------------------------------------
class myMenuRecordingDetails:public cOsdMenu
{
 private:
  int priority,lifetime;
  cRecording *recording;
  myMenuRecordings *menurecordings;
 public:
  myMenuRecordingDetails(cRecording *Recording);
  virtual eOSState ProcessKey(eKeys Key);
  static bool ModifyInfo(cRecording *Recording, const char *Info);
};
