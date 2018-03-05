// --- cMenuRecordingUndeleteItem ----------------------------------------------

class cMenuRecordingUndeleteItem : public cOsdItem {
private:
#if VDRVERSNUM >= 20301
  cRecording *recording;
#else
  cRecording *recording;
#endif
  char *filename;
  char *name;
  char *namen;
  int level;
  int totalEntries, newEntries;
public:
#if VDRVERSNUM >= 20301
  cMenuRecordingUndeleteItem(cRecording *Recording, int Level);
#else
  cMenuRecordingUndeleteItem(cRecording *Recording, int Level);
#endif
  ~cMenuRecordingUndeleteItem();
  void IncrementCounter(bool New);
  const char *FileName(void) { return filename; }
  const char *Name(void) { return name; }
  int Level(void) { return level; }
  bool IsDirectory(void) { return name != NULL; }
#if VDRVERSNUM >= 20301
  cRecording *Recording(void) { return recording; }
#else
  cRecording *Recording(void) { return recording; }
#endif
};

// --- cMenuRecordingsUndelete --------------------------------------------

class cMenuRecordingsUndelete : public cOsdMenu {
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
  bool IsMenuRecordingUndeleteItem(cOsdItem *Item);
  bool IsDirectory(cOsdItem *Item);
  eOSState Remove(void);
  eOSState Undelete(void);
  eOSState Info(void);
  eOSState Sort(void);
#if VDRVERSNUM >= 20301
  cStateKey recordingsStateKey;
#endif
protected:
  cString DirectoryName(void);
public:
  cMenuRecordingsUndelete(const char *Base = NULL, int Level = 0, bool OpenSubMenus = false, const cRecordingFilter *Filter = NULL);
  ~cMenuRecordingsUndelete(void);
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
#if VDRVERSNUM >= 20301
  cMenuRecording(const cRecording *Recording, bool WithButtons = false);
#else
  cMenuRecording(cRecording *Recording, bool WithButtons = false);
#endif
  virtual void Display(void);
  virtual eOSState ProcessKey(eKeys Key);
};
