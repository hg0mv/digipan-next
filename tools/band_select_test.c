/* DigiPan Next - unit test of band_select() (make check, Linux). The program is included as a whole, with its main renamed;
   no window and no radio: a small fake rigctld on a local socket. GPL-3.0-or-later. */
#define main digipan_main
#include "../digipan_next_ui_stream.c"
#undef main

static int fails=0;
#define OK(cond) do { if(!(cond)) { fails++; printf("FAIL line %d: %s (msg \"%s\")\n",__LINE__,#cond,tx_msg); } } while(0)

static atomic_int fake_mode;               /* 0 accepts, 1 refuses, 2 never answers */
static atomic_int fake_got;                /* commands received */
static void *fake_client(void *arg) {
    int fd=(int)(intptr_t)arg; char b[64];
    while(recv(fd,b,sizeof b,0)>0) {
        atomic_fetch_add(&fake_got,1);
        const char *a=atomic_load(&fake_mode)==0?"RPRT 0\n":"RPRT -1\n";
        if(atomic_load(&fake_mode)!=2) send(fd,a,strlen(a),MSG_NOSIGNAL);
    }
    close(fd); return NULL;
}
static void *fake_accept(void *arg) {
    for(;;) { int c_=accept((int)(intptr_t)arg,NULL,NULL); if(c_<0) return NULL; pthread_t t; pthread_create(&t,NULL,fake_client,(void *)(intptr_t)c_); }
}
/* 20m: one channel with text not yet looked at, a pending PSK Reporter call, an old dial, a log form. */
static void old_band(void) {
    tx_set_msg(""); atomic_store(&fake_got,0);
    chans[0].used=1; chans[0].total=50; chans[0].rep_from=0; chans[0].scan_from=0;
    memset(pr_pend,0,sizeof pr_pend); pr_pend[0].n=1;
    pr_dial_hz=14070000; pr_dial_t=123;
    snprintf(pk_dial,sizeof pk_dial,"14.070"); snprintf(lg_freq,sizeof lg_freq,"14.07100");
    snprintf(his_call,sizeof his_call,"HA1ABC"); log_auto[0]=1;          /* filled in from the received text */
    snprintf(lg_name,sizeof lg_name,"Typed"); log_auto[1]=0;             /* typed by the operator */
    snprintf(log_dupe,sizeof log_dupe,"DUPE: HA1ABC 20m"); log_dupe_hard=1;
}
int main(void) {
    char home[]="/tmp/band_test_XXXXXX"; if(!mkdtemp(home)) return 1;
    setenv("HOME",home,1);                                              /* the config is saved here, not in the real one */
    int ls=socket(AF_INET,SOCK_STREAM,0); struct sockaddr_in a={0}; socklen_t al=sizeof a;
    a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    if(bind(ls,(struct sockaddr *)&a,al)||listen(ls,4)||getsockname(ls,(struct sockaddr *)&a,&al)) return 1;
    pthread_t t; pthread_create(&t,NULL,fake_accept,(void *)(intptr_t)ls);
    snprintf(rig_host,sizeof rig_host,"127.0.0.1"); rig_port=ntohs(a.sin_port); rig_enabled=1;
    const int b40=2;

    old_band(); band_select(b40);                                        /* accepted */
    OK(!strcmp(tx_msg,"40m: 7.040 MHz"));
    OK(!strcmp(pk_dial,"7.040")&&pr_dial_hz==7040000&&pr_pend[0].n==0&&chans[0].rep_from==50);
    OK(chans[0].scan_from==50);                                          /* old text must not fill the log any more */
    OK(!his_call[0]&&!strcmp(lg_name,"Typed"));                          /* decoded call goes, typed name stays */
    OK(!log_dupe[0]&&!log_dupe_hard);

    atomic_store(&fake_mode,1); old_band(); band_select(b40);            /* refused: nothing changes */
    OK(!strcmp(tx_msg,"Rig: frequency not accepted"));
    OK(!strcmp(pk_dial,"14.070")&&pr_dial_hz==14070000&&pr_pend[0].n==1&&chans[0].rep_from==0&&!strcmp(his_call,"HA1ABC"));

    atomic_store(&fake_mode,2); old_band(); band_select(b40);            /* no answer: the radio may or may not have moved */
    OK(!strcmp(tx_msg,"Rig: no answer - check the frequency"));
    OK(pr_pend[0].n==0&&chans[0].rep_from==50&&chans[0].scan_from==50);
    OK(pr_dial_hz==0&&pr_dial_t==0);                                     /* no reports until the radio was read again */
    OK(!lg_freq[0]);

    atomic_store(&fake_mode,0); atomic_store(&rig_busy,1); old_band(); band_select(b40);   /* Apply / Test PTT running */
    OK(!strcmp(tx_msg,"Wait for the radio setup to finish"));
    OK(atomic_load(&fake_got)==0&&!strcmp(pk_dial,"14.070")&&pr_pend[0].n==1);
    atomic_store(&rig_busy,0);

    atomic_store(&tx_req,1); old_band(); band_select(b40); atomic_store(&tx_req,0);
    OK(!strcmp(tx_msg,"Stop TX before changing the band")&&atomic_load(&fake_got)==0&&!strcmp(pk_dial,"14.070"));

    rig_enabled=0; old_band(); band_select(b40);                         /* no CAT */
    OK(!strcmp(tx_msg,"No CAT: tune the radio to 7.040 MHz")&&!strcmp(pk_dial,"7.040"));

    { char p[400]; snprintf(p,sizeof p,"%s/.config/digipan/config",home); unlink(p);
      snprintf(p,sizeof p,"%s/.config/digipan",home); rmdir(p); snprintf(p,sizeof p,"%s/.config",home); rmdir(p); rmdir(home); }
    if(fails) { printf("band_select: %d check(s) failed\n",fails); return 1; }
    printf("band_select: all tests passed\n"); return 0;
}
