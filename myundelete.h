// --- myMenuUndeleteRecordingItem ----------------------------------------------

class myMenuUndeleteRecordingItem : public cOsdItem {
private:
  cRecording *recording;
  char *filename;
  char *name;
  char *namen;
  int level;
  int totalEntries, newEntries;
public:
  myMenuUndeleteRecordingItem(cRecording *Recording, int Level);
  ~myMenuUndeleteRecordingItem();
  void IncrementCounter(bool New);
  const char *FileName(void) { return filename; }
  const char *Name(void) { return name; }
  int Level(void) { return level; }
  bool IsDirectory(void) { return name != NULL; }
  cRecording *Recording(void) { return recording; }
};

// --- myMenuUndeleteRecordings --------------------------------------------

class myMenuUndeleteRecordings : public cOsdMenu {
private:
  char *base;
  int level;
  int recordingsState;
  int helpKeys;
  static cString path;
  static cString fileName;
  void SetHelpKeys(void);
  const cRecordingFilter *filter;
  void Set(bool Refresh = false);
  bool Open(bool OpenSubMenus = false);
  bool IsMenuUndeleteRecordingItem(cOsdItem *Item);
  bool IsDirectory(cOsdItem *Item);
  eOSState Remove(void);
  eOSState Undelete(void);
  eOSState Info(void);
  eOSState Sort(void);
  cStateKey recordingsStateKey;
protected:
  cString DirectoryName(void);
public:
  myMenuUndeleteRecordings(const char *Base = NULL, int Level = 0, bool OpenSubMenus = false, const cRecordingFilter *Filter = NULL);
  ~myMenuUndeleteRecordings(void);
  virtual eOSState ProcessKey(eKeys Key);
};

// --- cMenuRecording -------------------------------------------------------

class cMenuRecording : public cOsdMenu {
private:
  const cRecording *recording;
  cString originalFileName;
  int recordingsState;
  bool withButtons;
  bool RefreshRecording(void);
public:
  cMenuRecording(const cRecording *Recording, bool WithButtons = false);
  virtual void Display(void);
  virtual eOSState ProcessKey(eKeys Key);
};
