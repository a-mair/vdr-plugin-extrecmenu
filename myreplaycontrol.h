class myReplayControl : public cReplayControl
{
 private:
   bool fCallPlugin;
 public:
   myReplayControl();
   ~myReplayControl();
   eOSState ProcessKey(eKeys Key);
};
