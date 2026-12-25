/******************************************************************************
 Functions coded by Flier (THANX to Sheik!!)

 PrintMessage        Prints received message
 HandleSplit         Handles net splits
 CheckJoin           Checks the joined person
 HandleJoin          Handles net joins
 ChannelJoin         This executes when you join a channel
 HandleInvite        Handles invite requests
 HandleKills         Handles operator kills
 HandleNickChange    Handles nick change
 HandleMyKick        Handles my kicks
 HandleKick          Handles kicks
 HandleTabNext       Insert next tab key entry
 HandleTabPrev       Insert previous tab key entry
 EndOfBans           Handles end of bans reply
 HandleNotice        Handles received notice
 HandleClosedConn    Handles closed connections from server
 HandleRename        Handles on the fly renaming of files
 HandleFlood         Handles flooding
 ModeLocked          Locks channel mode
 CheckLock           Checks if there is a need to lock mode back
 HandleEndOfWho      Handles end of who reply
 CTCPCloakingToggle  Toggles CTCP cloaking on/off
 Check4WordKick      Checks if wordkick should take place
 AddBan              This adds ban to ban list
 RemoveBan           This removes ban from ban list
 UnbanIt             Really unbans user
 TBan                Shows all bans and asks which one you wanna remove
 HandleFakes         Handles fakes
 ModeUnlocked        Unlocks channel mode
 ScatterKick         Kicks nick with funny message
 RandomScatterKick   Randomly picks funny message and kicks nick
 LastNoticeKick      Kicks nick with last notice
 NickStat            Prints some statistics about nick
 AddNotify           Adds user to notify list
 RemoveNotify        Removes user from notify list
 HandleNotifyOn      Handles notify
 HandleUserhost      Adds userhost info to notify list
 HandleNotifyOff     Handles notify off
 HandleNotifyOffUh   Handles notify userhost off
 ListNotify          Lists all users on notify list
 ClearBans           Clears my stuff in ChannelList (bans, hash list)
 HandleGotOps        Handles all things when you get ops
 MyQuit              This executes when you quit from IRC
 AddDelayOp          Adds user to delay op list
 AddDelayNotify      Adds nick to delay notify list
 AddServer           Adds given server to server list
 RemoveServer        Removes given server from server list
 ListServers         Lists all servers on server list
 IsBanned            Returns 1 if user is banned on channel, else 0
 PickSignOff         Randomly picks sign off message
 PickScatterKick     Randomly picks scatter kick
 ClearTab            Clears tabkey list
 HandleLinks         This handles links reply from server
 ListSplitedServers  Prints all servers missing from links info
 ShowKill            This will print out the sucker that last killed you
******************************************************************************/

/*
 * $Id: edit4.c,v 1.123 2009-12-21 14:14:17 f Exp $
 */

#include "irc.h"
#include "vars.h"
#include "ircaux.h"
#include "window.h"
#include "whois.h"
#include "hook.h"
#include "input.h"
#include "ignore.h"
#include "keys.h"
#include "names.h"
#include "alias.h"
#include "history.h"
#include "funny.h"
#include "ctcp.h"
#include "dcc.h"
#include "translat.h"
#include "output.h"
#include "notify.h"
#include "numbers.h"
#include "status.h"
#include "screen.h"
#include "server.h"
#include "edit.h"
#include "ircterm.h"
#include "list.h"
#include "struct.h"
#include "parse.h"
#include "myvars.h"
#include "whowas.h"
#include "scandir.h"
#include "colorhash.h"

void   ListBansPage _((char *));
void   ListBansPrompt _((char *, char *));
void   MyQuitPrompt _((char *, char *));
void   AddDelayOp _((char *, char *, int));
void   AddDelayNotify _((char *));
void   SendNotification _((int, char *));
int    IsBanned _((char *, char *, int, ChannelList *));
char   *PickSignOff _((void));
#ifdef SCKICKS
char   *PickScatterKick _((int));
#endif
#ifdef CELE
char   *CeleSignoff _((void));
#endif
extern char *CelerityNtfy;

extern NickList *CheckJoiners _((char *, char *, int , ChannelList *));
extern struct words *CheckLine _((char *, char *));
extern void AwaySave _((char *, int));
extern void AddNick2List _((char *, int));
extern int  AddSplitter _((char *, char *, char *));
extern int  Check4Fake _((char *));
extern struct friends *CheckUsers _((char *, char *));
extern void Check4Join _((char *, char *, size_t, char *));
extern int  CheckChannel _((char *, char *));
extern void NickNext _((void));
#ifdef EXTRAS
extern void FixName _((char *, size_t));
#endif
extern void ClearKey _((char *, char *, char *));
extern void Cdcc _((char *, char *, char *));
extern int  readln _((FILE *, char *));
extern void NextArg _((char *, char **, char *, size_t));
extern void PrintSetting _((char *, char *, char *, char *));
extern char *OpenCreateFile _((char *, int));
extern void PrintSynch _((ChannelList *));
extern void StripAnsi _((char *, char *, int));
extern int  matchmcommand _((char *, int));
extern int  GrabURL _((char *, char *, size_t, char *, char *, char *, int));
extern void Ignore _((char *, char *, char *));
extern void CheckPermBans _((ChannelList *));
#ifdef EXTRAS
void CheckLock _((char *, int, ChannelList *));
#endif
#if defined(EXTRAS) || defined(FLIER)
extern void CheckInvite _((char *, char *, int));
#endif
extern void NotChanOp _((char *));
extern void NoWindowChannel _((void));
extern void PrintUsage _((char *));
extern void ColorUserHost _((char *, char *, char *, int));
extern int  AddLast _((List *, List *));
extern NickList *find_in_hash _((ChannelList *, char *));
extern void HandleDelayOp _((char *));
extern void HandleDelayNotify _((char *));
extern void BanIt _((char *, char *, char *, int, ChannelList *, int));
#ifdef WANTANSI
extern void FixColorAnsi _((char *));
#endif
extern int  CheckServer _((int));
extern void CdccQueueNickChange _((char *, char *));
extern char *FormatTime _((int));
extern void AddJoinKey _((int, char *));
extern int  DecryptMessage _((char *, char *));
#ifdef EXTRAS
extern void CheckTopic _((char *, int, ChannelList *));
#endif
extern char *TimeStamp _((int));
extern struct autobankicks *FindShit _((char *, char *));
extern void ChannelLogReport _((char *, ChannelList *));
extern void ChannelLogSave _((char *, ChannelList *));
#ifdef HAVE_GMP
extern void FishAddRemoteKey _((char *, char *));
#endif

extern void e_channel _((char *, char *, char *));
extern void timercmd _((char *, char *, char *));
extern void me _((char *, char *, char *));
extern void waitcmd _((char *, char *, char *));
extern char *recreate_mode _((ChannelList *));

static struct bans *tmpbn;
static struct bans *tmpbanlist;
static int listcount;

void *ComplLast;      /* Last completion string used */
void *ComplNext;      /* Next completion element to use */

extern NotifyList *notify_list;

extern NickList *tabnickcompl;

extern DCC_list *ClientList;

extern IrcCommand irc_command[];

extern IrcVariable irc_variable[];

/* Prints received message */
void PrintMessage(char *nick, char *userhost, char *msg, int print, int iscrypted)
{
    int  numurl = 0;
    char *thing;
    char *message;
    char *filepath = NULL;
    char tmpbuf1[mybufsize];
#ifdef WANTANSI
    char tmpbuf2[mybufsize];
    char nbuf[COLORIZED_NICK_LEN];
    char atbuf[mybufsize];
#endif
    char tmpbuf3[mybufsize];
    char tmpbuf4[mybufsize];
#ifndef TDF
    char *stampbuf = TimeStamp(2);
#endif
    char *cstr = empty_string;

    if (!(userhost && *userhost)) userhost = NULL;
#ifdef HAVE_ICONV_H
    if (get_int_var(HIGH_ASCII_VAR)) thing = "\342\210\231";
#else
    if (get_int_var(HIGH_ASCII_VAR)) thing = "ù";
#endif /* HAVE_ICONV_H */
    else thing = "*";
    if (URLCatch) {
        filepath = OpenCreateFile("ScrollZ.notepad", 1);
        numurl = GrabURL(msg,tmpbuf4,sizeof(tmpbuf4),filepath,nick,
#ifdef WANTANSI
                         CmdsColors[COLMSG].color3,
#else
                         NULL,
#endif
                         iscrypted
                         );
        message = tmpbuf4;
    }
    else message = msg;
/**************************** PATCHED by Flier ******************************/
#ifdef WANTANSI
    colorize_at_nicks(message, atbuf, sizeof(atbuf));
    strmcpy(tmpbuf4, atbuf, sizeof(tmpbuf4));
    message = tmpbuf4;
#endif
/****************************************************************************/
    *tmpbuf3 = '\0';
#ifdef WANTANSI
#ifdef CELECOSM
    if (ExtMes && userhost)
        ColorUserHost(userhost, CmdsColors[COLMSG].color2, tmpbuf2, 1);
    else *tmpbuf2 = '\0';
    snprintf(tmpbuf1, sizeof(tmpbuf1), "%s[%s%s%s%s%s%s]%s %s%s%s",
            CmdsColors[COLMSG].color5, Colors[COLOFF],
            CmdsColors[COLMSG].color1, colorize_nick(nick, nbuf, sizeof(nbuf)), Colors[COLOFF], tmpbuf2,
            CmdsColors[COLMSG].color5, Colors[COLOFF],
            CmdsColors[COLMSG].color3, message, Colors[COLOFF]);
    if (Stamp<2)
        snprintf(tmpbuf3, sizeof(tmpbuf3), "  <%s%s%s>",
                 CmdsColors[COLMSG].color4, update_clock(0, 0, GET_TIME), Colors[COLOFF]);
#else  /* CELECOSM */
    snprintf(tmpbuf1, sizeof(tmpbuf1), "%s%s%s%s%s %s%s%s",
            thing, CmdsColors[COLMSG].color1, colorize_nick(nick, nbuf, sizeof(nbuf)), Colors[COLOFF], thing,
            CmdsColors[COLMSG].color3, message, Colors[COLOFF]);
    if (ExtMes && userhost) {
        ColorUserHost(userhost, CmdsColors[COLMSG].color2, tmpbuf2, 1);
#ifdef TDF
        snprintf(tmpbuf3, sizeof(tmpbuf3), "  <[%s%s%s]%s>",
                CmdsColors[COLMSG].color4, update_clock(0, 0, GET_TIME), Colors[COLOFF],
                tmpbuf2);
#else  /* TDF */
        if (Stamp < 2)
            snprintf(tmpbuf3, sizeof(tmpbuf3), "  %s [%s%s%s]", tmpbuf2,
                    CmdsColors[COLMSG].color4, update_clock(0, 0, GET_TIME),
                    Colors[COLOFF]);
        else snprintf(tmpbuf3, sizeof(tmpbuf3), "  %s", tmpbuf2);
#endif /* TDF */
    }
#endif /* CELECOSM */
#else  /* WANTANSI */
    snprintf(tmpbuf1, sizeof(tmpbuf1), "%s%s%s %s", thing, nick, thing, message);
    if (ExtMes && userhost) {
        if (Stamp < 2) snprintf(tmpbuf3, sizeof(tmpbuf3), "  (%s) [%s]", userhost,
                                update_clock(0, 0, GET_TIME));
        else snprintf(tmpbuf3, sizeof(tmpbuf3), "  (%s)", userhost);
    }
#endif /* WANTANSI */
    if (iscrypted == 2) cstr = "[*]";
    else if (iscrypted) cstr = "[!]";
#ifdef TDF
    if (print) put_it("%s%s%s", cstr, tmpbuf1, tmpbuf3);
#else
    if (print) put_it("%s%s%s%s", stampbuf, cstr, tmpbuf1, tmpbuf3);
#endif
    StripAnsi(message, tmpbuf3, 2);
    if (!(userhost && *userhost)) userhost = empty_string;
    snprintf(tmpbuf1, sizeof(tmpbuf1), "*%s* %s  (%s [%s])", nick, tmpbuf3, userhost,
             update_clock(0, 0, GET_TIME));
    malloc_strcpy(&(server_list[from_server].LastMessage), tmpbuf1);
    snprintf(tmpbuf1, sizeof(tmpbuf1),"*%s* %s  (%s)", nick, tmpbuf3, userhost);
    if (away_set || LogOn) {
       AwaySave(tmpbuf1, SAVEMSG);
       AwayMsgNum++;
       update_all_status(0);
    }
    SendNotification(NOTIFYMSG, tmpbuf1);
    AddNick2List(nick, from_server);
    if (URLCatch && URLCatch < 3 && numurl)
        say("Added %d URL%s to NotePad (%c%s%c)",numurl, numurl == 1 ? "" : "s",
            bold, filepath, bold);
}

/* Handles net splits */
void HandleSplit(char *reason, char *nick, char *channel, int *netsplit)
{
    *netsplit=0;
    if (!NHDisp) return;
    if (wild_match("*.* *.*",reason) && !Check4Fake(reason)) {
        if (AddSplitter(nick,channel,reason)) *netsplit=2;
        else *netsplit=1;
    }
}

/* Do the shitlist action */
void DoShitList(NickList *tmpjoiner, char *nick, char *channel, ChannelList *chan)
{
    char *comment;
    char *tmpignore;
    char tmpbuf[mybufsize / 2];
    struct autobankicks *tmpabk = tmpjoiner->shitlist;

    if ((tmpabk->shit) & SLBAN) {
        if (!(tmpjoiner->chanop))
            send_to_server("MODE %s +b %s", channel, tmpabk->userhost);
        else
            send_to_server("MODE %s -o+b %s %s", channel, nick, tmpabk->userhost);
    }
    if ((tmpabk->shit) & SLTIMEDBAN) {
        if (!(tmpjoiner->chanop))
            send_to_server("MODE %s +b %s", channel, tmpabk->userhost);
        else
            send_to_server("MODE %s -o+b %s %s", channel, nick, tmpabk->userhost);
        snprintf(tmpbuf, sizeof(tmpbuf), "-INV %d MODE %s -b %s",
                 BanTime, channel, tmpabk->userhost);
        timercmd("TIMER", tmpbuf, NULL);
    }
    if ((tmpabk->shit) & SLKICK) {
        if (tmpabk->reason[0]) comment = tmpabk->reason;
        else comment = DefaultABK;
#ifdef CELE
        send_to_server("KICK %s %s :%s %s>", channel, nick, comment, CelerityL);
#else  /* CELE */
        send_to_server("KICK %s %s :%s", channel, nick, comment);
#endif /* CELE */
    }
    if ((tmpabk->shit) & SLIGNORE) {
        tmpignore = index(tmpabk->userhost, '!');
        if (tmpignore) tmpignore++;
        else tmpignore = tmpabk->userhost;
        snprintf(tmpbuf, sizeof(tmpbuf), "%s ALL", tmpignore);
        Ignore(NULL, tmpbuf, tmpbuf);
    }
}

/* Checks joined person */
NickList *CheckJoin(char *nick, char *userhost, char *channel, int server, ChannelList *tmpchan)
{
    int  privs;
    char flag = 0;
    int  ischanop;
    char tmpbuf[mybufsize / 4];
    NickList *tmpjoiner;
    ChannelList *chan;

    if (tmpchan) chan = tmpchan;
    else chan = lookup_channel(channel, server, 0);
    if (!chan) return(NULL);
    tmpjoiner = CheckJoiners(nick, channel, server, chan);
    if (tmpjoiner && tmpjoiner->frlist && !(tmpjoiner->frlist->passwd))
        privs = tmpjoiner->frlist->privs;
    else privs = 0;
    ischanop = HAS_OPS(chan->status);
    snprintf(tmpbuf, sizeof(tmpbuf), "%s!%s", nick, userhost);
    if (!privs && ischanop && chan->KickOnBan && IsBanned(tmpbuf, channel, server, chan))
#ifdef CELE
        send_to_server("KICK %s %s :Banned %s", channel, nick, CelerityL);
#else  /* CELE */
        send_to_server("KICK %s %s :Banned", channel, nick);
#endif /* CELE */
    else if (!privs && ischanop && tmpjoiner && tmpjoiner->shitlist && chan->BKList)
        DoShitList(tmpjoiner, nick, channel, chan);
    if (ischanop && tmpjoiner && chan->FriendList &&
        ((privs & FLAUTOOP) | (privs & FLINSTANT))) {
	if (chan->status & CHAN_CHOP) {
	    if (privs & FLOP) flag = 'o';
	    else if (privs & FLHOP) flag = 'h';
	    else if (privs & FLVOICE) flag = 'v';
	}
        else {
	    if (privs & FLVOICE) flag = 'v';
	}
	if (flag) {
	    if ((privs & FLINSTANT) || !AutoOpDelay)
		send_to_server("MODE %s +%c %s", channel, flag, nick);
	    else
		AddDelayOp(channel, nick, flag);
	}
    }
    return(tmpjoiner);
}

/* Handles net joins */
int HandleJoin(NickList *tmpnick, char *nick, char *userhost, char *channel, ChannelList *chan)
{
    char *servername;
    char *tmpstr;
    char *server;
#ifdef WANTANSI
    char *colnick;
#endif
    char tmpbuf1[mybufsize / 4];
#ifdef WANTANSI
    char tmpbuf2[mybufsize / 4];
    char nbuf[COLORIZED_NICK_LEN];
    char cbuf[COLORIZED_CHANNEL_LEN];
#endif

    servername = tmpbuf1;
    Check4Join(userhost, servername, sizeof(tmpbuf1), channel);
    if (!strcmp(servername, "000")) {
#ifdef WANTANSI
        if (tmpnick && tmpnick->frlist && tmpnick->frlist->privs)
            colnick = CmdsColors[COLJOIN].color5;
        else if (tmpnick && tmpnick->shitlist && tmpnick->shitlist->shit)
            colnick = CmdsColors[COLJOIN].color6;
        else colnick = CmdsColors[COLJOIN].color1;
        ColorUserHost(userhost, CmdsColors[COLJOIN].color2, tmpbuf1, 1);
        say("%s%s%s %s has joined channel %s%s%s",
            colnick, colorize_nick(nick, nbuf, sizeof(nbuf)), Colors[COLOFF], tmpbuf1,
            CmdsColors[COLJOIN].color3, colorize_channel(channel, cbuf, sizeof(cbuf)), Colors[COLOFF]);
#else
        say("%s (%s) has joined channel %s", nick, userhost, channel);
#endif
        if (chan->ChanLog) {
            char tmpbuf2[mybufsize];

            snprintf(tmpbuf2, sizeof(tmpbuf2), "%s (%s) has joined channel %s",
                     nick, userhost, channel);
            ChannelLogSave(tmpbuf2, chan);
        }
        return(1);
    }
    else if (strcmp(servername, "111")) {
        if (NHDisp) {
            tmpstr = tmpbuf1;
            server = new_next_arg(tmpstr, &tmpstr);
#ifdef WANTANSI
            snprintf(tmpbuf2, sizeof(tmpbuf2), "%sNetjoined%s%s%s%s%s : ",
                    CmdsColors[COLNETSPLIT].color1, Colors[COLOFF],
                    Stamp < 2 ? " at " : empty_string,
                    CmdsColors[COLNETSPLIT].color2,
                    Stamp < 2 ? update_clock(0, 0, GET_TIME) : empty_string,
                    Colors[COLOFF]);
            say("%s[%s%s%s %s<-%s %s%s%s]", tmpbuf2,
                CmdsColors[COLNETSPLIT].color3, tmpstr, Colors[COLOFF],
                CmdsColors[COLNETSPLIT].color6, Colors[COLOFF],
                CmdsColors[COLNETSPLIT].color3, server, Colors[COLOFF]);
#else
            say("Netjoined%s%s : [%s <- %s]",
                Stamp < 2 ? " at " : empty_string,
                Stamp < 2 ? update_clock(0, 0, GET_TIME) : empty_string, tmpstr, server);
#endif
        }
    }
    return(0);
}

/* This executes when you join a channel */
NickList *ChannelJoin(char *nick, char *channel, ChannelList *chan)
{
    char tmpbuf[mybufsize / 4 + 1];
    NickList *tmpjoiner; 

    if (server_list[from_server].SZUnban < 2)
        server_list[from_server].SZUnban = 3;
    else server_list[from_server].SZUnban += 2;
    if (chan->gotwho == 0) server_list[from_server].SZWho++;
    tmpjoiner = CheckJoiners(nick, channel, from_server, chan);
    strmcpy(tmpbuf, nick, sizeof(tmpbuf));
    strmcat(tmpbuf, "/", sizeof(tmpbuf) - 1);
    strmcat(tmpbuf, channel, sizeof(tmpbuf) - 1);
#ifdef WANTANSI
    FixColorAnsi(tmpbuf);
#endif
    malloc_strcpy(&(server_list[from_server].LastJoin), tmpbuf);
#ifndef CELEHOOK
    do_hook(JOIN_ME_LIST, "%s", channel);
#endif
#ifdef ACID
    chan->TryRejoin = 0;
#endif
    ChannelLogReport("started", chan);
    return(tmpjoiner);
}

/* Handles invite requests */
void HandleInvite(char *nick, char *userhost, char *channel)
{
    int  isfake=0;
    int  printinv=1;
    char *tmpstr;
    char tmpbuf1[mybufsize];
#ifdef WANTANSI
    char tmpbuf2[mybufsize/4];
    char inbuf[COLORIZED_NICK_LEN];
    char icbuf[COLORIZED_CHANNEL_LEN];
#endif
    struct friends *tmpfriend;
    ChannelList *chan;

#ifdef WANTANSI
    ColorUserHost(userhost,CmdsColors[COLINVITE].color2,tmpbuf2,1);
#endif
    for (tmpstr=channel;*tmpstr;tmpstr++)
        if ((unsigned char)*tmpstr<' ') {
            isfake=1;
            break;
        }
#ifdef WANTANSI
    snprintf(tmpbuf1,sizeof(tmpbuf1),"%s%s%s %s invites you to channel %s%s%s",
            CmdsColors[COLINVITE].color1,colorize_nick(nick, inbuf, sizeof(inbuf)),Colors[COLOFF],tmpbuf2,
            CmdsColors[COLINVITE].color3,colorize_channel(channel, icbuf, sizeof(icbuf)),Colors[COLOFF]);
    if (isfake) {
        snprintf(tmpbuf2,sizeof(tmpbuf2)," - %sfake%s",CmdsColors[COLINVITE].color4,Colors[COLOFF]);
        strmcat(tmpbuf1,tmpbuf2,sizeof(tmpbuf1) - 1);
    }
#else
    snprintf(tmpbuf1,sizeof(tmpbuf1),"%s (%s) invites you to channel %s",nick,userhost,channel);
    if (isfake) strmcat(tmpbuf1," - fake",sizeof(tmpbuf1) - 1);
#endif
    chan=lookup_channel(channel,from_server,0);
    if (CompressModes && AutoJoinOnInv && chan) {
        if (chan->connected==CHAN_JOINING) printinv=0;
    }
    if (printinv) say("%s",tmpbuf1);
    if (away_set || LogOn) AwaySave(tmpbuf1,SAVEINVITE);
    if (chan && chan->ChanLog) ChannelLogSave(tmpbuf1,chan);
    if (isfake) return;
    snprintf(tmpbuf1,sizeof(tmpbuf1),"%s!%s",nick,userhost);
    tmpfriend=CheckUsers(tmpbuf1,NULL);
    if ((AutoJoinOnInv && CheckChannel(channel,AutoJoinChannels)) ||
        (tmpfriend && ((tmpfriend->privs)&FLJOIN))) {
        e_channel("JOIN",channel,NULL);
        if (printinv) {
#ifdef WANTANSI
            say("Auto joining %s%s%s",CmdsColors[COLINVITE].color3,colorize_channel(channel, icbuf, sizeof(icbuf)),Colors[COLOFF]);
#else
            say("Auto joining %s",channel);
#endif
        }
    }
}

/* Handles operator kills */
void HandleKills(int server, char *nick, char *userhost, char *reason)
{
    char tmpb[mybufsize / 2];
    time_t now = time(NULL);

    snprintf(tmpb, sizeof(tmpb), "You have been killed at %.24s by operator %s (%s) %s",
             ctime(&now), nick, userhost, reason);
    malloc_strcpy(&WhoKilled, tmpb);
    if (away_set || LogOn) AwaySave(tmpb, SAVEKILL);
}

/* Handles nick change */
void HandleNickChange(char *oldnick, char *newnick, char *userhost, int server)
{
    int  privs = 0;
    int  printed = 0;
    int  curserv = from_server;
    char *mynick;
    char tmpbuf[mybufsize / 2];
    time_t timenow;
    NickList *tmp;
    ChannelList *chan;
    struct nicks *nickstr;

    mynick = get_server_nickname(server);
    timenow = time((time_t *) 0);
    for (chan = server_list[server].chan_list; chan; chan = chan->next)
        if (chan->NickWatch) {
            if ((tmp = find_in_hash(chan, oldnick))) {
                tmp->nickc++;
                if (!(!my_stricmp(oldnick, mynick) || !my_stricmp(newnick, mynick))) {
                    if (tmp->frlist) privs = tmp->frlist->privs;
                    else privs = 0;
                    if (!(privs&(FLPROT | FLGOD))) {
                        snprintf(tmpbuf, sizeof(tmpbuf), "%s!%s", newnick, userhost);
                        tmp->shitlist = (struct autobankicks *) FindShit(tmpbuf, chan->channel);
                        if (tmp->shitlist && chan->BKList)
                            DoShitList(tmp, newnick, chan->channel, chan);
                        if (timenow-tmp->nickt >= NickTimer) {
                            tmp->curn = 1;
                            tmp->nickp = 0;
                            tmp->nickt = timenow;
                        }
                        else tmp->curn++;
                        if (!tmp->nickp && tmp->curn >= NickSensor && HAS_OPS(chan->status)) {
#ifdef CELE
                            send_to_server("KICK %s %s :Nick flood detected %s",
                                           chan->channel, oldnick, CelerityL);
#else  /* CELE */
                            send_to_server("KICK %s %s :Nick flood detected",
                                           chan->channel, oldnick);
#endif /* CELE */
#ifdef WANTANSI
                            if (!printed) {
                                say("%sNick flood%s detected by %s%s%s",
                                    CmdsColors[COLWARNING].color1, Colors[COLOFF],
                                    CmdsColors[COLWARNING].color2, newnick, Colors[COLOFF]);
                                printed = 1;
                            }
#else  /* WANTANSI */
                            if (!printed) {
                                say("%cNick flood%c detected by %s", bold, bold, newnick);
                                printed = 1;
                            }
#endif /* WANTANSI */
                            if (away_set || LogOn) {
                                snprintf(tmpbuf, sizeof(tmpbuf), "Nick flood detected by %s (%s)", newnick, userhost);
                                AwaySave(tmpbuf, SAVEMASS);
                            }
                            tmp->nickp = 1;
                        }
                    }
                }
            }
        }
    if (CheckServer(curserv)) {
        for (nickstr = server_list[curserv].nicklist; nickstr; nickstr = nickstr->next)
            if (!my_stricmp(nickstr->nick, oldnick))
                malloc_strcpy(&(nickstr->nick), newnick);
        for (nickstr = server_list[curserv].arlist; nickstr; nickstr = nickstr->next)
            if (!my_stricmp(nickstr->nick, oldnick))
                malloc_strcpy(&(nickstr->nick), newnick);
    }
    CdccQueueNickChange(oldnick, newnick);
    /* rename queried nick */
    if (curr_scr_win && curr_scr_win->query_nick &&
        !my_stricmp(oldnick, curr_scr_win->query_nick)) {
        char *ptr;
        NickList *tmp;

        if (curr_scr_win->query_nick) {
            char *oldnick;

            oldnick = curr_scr_win->query_nick;
            while (oldnick) {
                if ((ptr = (char *) index(oldnick,',')) != NULL) *(ptr++) = '\0';
                if ((tmp = (NickList *) remove_from_list((List **) &(curr_scr_win->nicks), oldnick)) != NULL) {
                    new_free(&tmp->nick);
                    new_free(&tmp->userhost);
                    new_free(&tmp);
                }
                oldnick = ptr;
            }
            new_free(&curr_scr_win->query_nick);
        }
        malloc_strcpy(&(curr_scr_win->query_nick), newnick);
        curr_scr_win->update |= UPDATE_STATUS;
        tmp = (NickList *) new_malloc(sizeof(NickList));
        tmp->nick = (char *) 0;
        tmp->userhost = (char *) 0;
        malloc_strcpy(&tmp->nick, newnick);
        add_to_list((List **) &(curr_scr_win->nicks), (List *) tmp);
        update_window_status(curr_scr_win, 0);
    }
}

/* Adds comment to buffer */
void AddComment(char *buffer, char *comment)
{
    char tmpbuf[mybufsize/2];

    if (comment && *comment) {
        snprintf(tmpbuf,sizeof(tmpbuf),"%s  (%s)",buffer,comment);
        strcpy(buffer,tmpbuf);
    }
}

/* Handles my kicks */
void HandleMyKick(char *mynick, char *nick, char *userhost, char *channel, char *comment)
{
    ChannelList *chan = NULL;
    char tmpbuf[mybufsize/2];

    if (ChanLog) chan = lookup_channel(channel, parsing_server_index, 0);
    if (away_set || LogOn || (chan && chan->ChanLog)) {
        snprintf(tmpbuf,sizeof(tmpbuf), "You have been kicked off channel %s by %s (%s)", channel, nick, userhost);
        AddComment(tmpbuf, comment);
        if (away_set || LogOn) AwaySave(tmpbuf, SAVEKICK);
        if (chan && chan->ChanLog) ChannelLogSave(tmpbuf, chan);
    }
}

/* Handles kicks */
void HandleKick(char *nick, char *who, char *userhost, char *channel, char *comment, int *frkick)
{
    int  privs=0;
    int  tmplevel=0;
    char *userh;
    char *mynick;
    char tmpbuf[mybufsize/2];
    time_t timenow;
    NickList *joiner;
    ChannelList *chan;

    chan=lookup_channel(channel,from_server,0);
    joiner=CheckJoiners(who,channel,from_server,chan);
    if (chan) chan->kick++;
    timenow=time((time_t *) 0);
    if (joiner && joiner->userhost) {
        userh=joiner->userhost;
        if (joiner->frlist) tmplevel=joiner->frlist->privs;
        else tmplevel=0;
        mynick=get_server_nickname(from_server);
        joiner=CheckJoiners(nick,channel,from_server,chan);
        if (joiner) {
            if (joiner->curk==0) joiner->kickp=0;
            if (timenow-joiner->kickt>=KickTimer) {
                joiner->curk=1;
                joiner->kickp=0;
                joiner->kickt=timenow;
            }
            else joiner->curk++;
            joiner->kick++;
        }
        if (my_stricmp(nick,mynick) && my_stricmp(nick,who)) {
            if (joiner && joiner->userhost && chan) {
                if (chan->FriendList && joiner->frlist) privs=joiner->frlist->privs;
                else privs=0;
                if (!(privs&(FLPROT | FLGOD))) {
                    if (joiner->curk>=KickSensor && joiner->curk<KickSensor*2) {
                        if (!(joiner->kickp) && chan->KickWatch) {
                            if (HAS_OPS(chan->status))
                                send_to_server("MODE %s -o %s",channel,nick);
#ifdef WANTANSI
                            say("%sMass kick%s detected on %s%s%s by %s%s%s",
                                CmdsColors[COLWARNING].color1,Colors[COLOFF],
                                CmdsColors[COLWARNING].color4,channel,Colors[COLOFF],
                                CmdsColors[COLWARNING].color2,nick,Colors[COLOFF]);
#else  /* WANTANSI */
                            say("%cMass kick%c detected on %s by %s",bold,bold,channel,
                                nick);
#endif /* WANTANSI */
                            if (away_set || LogOn || (chan && chan->ChanLog)) {
                                snprintf(tmpbuf,sizeof(tmpbuf),"Mass kick detected on %s by %s (%s)",
                                        channel,nick,userhost);
                                if (away_set || LogOn) AwaySave(tmpbuf,SAVEMASS);
                                if (chan && chan->ChanLog) ChannelLogSave(tmpbuf,chan);
                            }
                        }
                        joiner->kickp=1;
                    }
                    if (joiner->curk>=KickSensor*2) {
                        if (joiner->kickp<2 && chan->KickWatch && chan->KickOnFlood) {
                            if (HAS_OPS(chan->status))
#ifdef CELE
                                send_to_server("KICK %s %s :Kick flood detected %s",
                                               channel,nick,CelerityL);
#else  /* CELE */
                                send_to_server("KICK %s %s :Kick flood detected",
                                               channel,nick);
#endif /* CELE */
#ifdef WANTANSI
                            say("%sKick flood%s detected on %s%s%s by %s%s%s",
                                CmdsColors[COLWARNING].color1,Colors[COLOFF],
                                CmdsColors[COLWARNING].color4,channel,Colors[COLOFF],
                                CmdsColors[COLWARNING].color2,nick,Colors[COLOFF]);
#else  /* WANTANSI */
                            say("%cKick flood%c detected on %s by %s",bold,bold,channel,
                                nick);
#endif /* WANTANSI */
                            if (away_set || LogOn || (chan && chan->ChanLog)) {
                                snprintf(tmpbuf,sizeof(tmpbuf),"Kick flood detected on %s by %s (%s)",
                                        channel,nick,userhost);
                                if (away_set || LogOn) AwaySave(tmpbuf,SAVEMASS);
                                if (chan && chan->ChanLog) ChannelLogSave(tmpbuf,chan);
                            }
                        }
                        joiner->kickp=2;
                    }
                }
            }
            if (chan && chan->FriendList && (tmplevel&(FLPROT | FLGOD))) {
                if (HAS_OPS(chan->status)) {
                    if ((tmplevel&FLGOD) && !(privs&FLGOD))
                        send_to_server("MODE %s -o %s",channel,nick);
                    if ((tmplevel&1) && ((tmplevel&(FLPROT | FLGOD)) ||
                                         ((tmplevel&FLPROT) && !(privs&FLGOD))))
                        send_to_server("INVITE %s %s",who,channel);
                }
                if (away_set || LogOn || (chan && chan->ChanLog)) {
                    snprintf(tmpbuf,sizeof(tmpbuf),"%s (%s) has been kicked off channel %s by %s (%s)",
                            who,userh,channel,nick,userhost);
                    AddComment(tmpbuf,comment);
                    if (away_set || LogOn) AwaySave(tmpbuf,SAVEPROT);
                    if (chan && chan->ChanLog) ChannelLogSave(tmpbuf,chan);
                }
            }
        }
    }
    *frkick=tmplevel;
}

/* Inserts nick from tabkey list */
void InsertTabNick(void) {
    int curserv=from_server;
    char *nickstr;
    char *cmdchars;

    if (server_list[curserv].nickcur) {
        input_clear_line(0,(char *) 0);
        if (!(cmdchars=get_string_var(CMDCHARS_VAR))) cmdchars=DEFAULT_CMDCHARS;
        input_add_character(*cmdchars,NULL);
        input_add_character('m',NULL);
        input_add_character('s',NULL);
        input_add_character('g',NULL);
        input_add_character(' ',NULL);
        for (nickstr=(server_list[curserv].nickcur)->nick;nickstr && *nickstr;nickstr++)
            input_add_character(*nickstr,NULL);
        input_add_character(' ',NULL);
    }
}

/* Check if given channel still exists */
int ChannelExists(ChannelList *chan)
{
    ChannelList *tmpchan;

    for (tmpchan=server_list[from_server].chan_list;tmpchan;tmpchan=tmpchan->next)
        if (tmpchan==chan) return(1);
    return(0);
}

/* Check if given string is a command, matches given command against
   string taking in account first command character defined by user */
int IsCmdLine(char *str, char *cmd, int len)
{
    char *cmdchars;
    char cmdbuf[mybufsize / 16 + 1];

    if (!(cmdchars = get_string_var(CMDCHARS_VAR))) cmdchars = DEFAULT_CMDCHARS;
    snprintf(cmdbuf, sizeof(cmdbuf), "%c%s", *cmdchars, cmd);
    if (len && !my_strnicmp(str, cmdbuf, len + 1)) return(1);
    else return (!my_stricmp(str, cmdbuf));
}

static int ComplIsDCC;  /* ComplLast/ComplNext point into DCC list */

/* Drop completion state pointing to freed DCC entries, nicks or channels */
static void ValidateComplState(void)
{
    int found;
    DCC_list *dcc_p;
    ChannelList *chan_p;
    NickList *nick_p;

    if (ComplIsDCC) {
        found = !ComplLast;
        for (dcc_p = ClientList; dcc_p && !found; dcc_p = dcc_p->next)
            if ((void *) dcc_p->user == ComplLast ||
                (void *) dcc_p->description == ComplLast) found = 1;
        if (found && ComplNext) {
            found = 0;
            for (dcc_p = ClientList; dcc_p; dcc_p = dcc_p->next)
                if ((void *) dcc_p == ComplNext) {
                    found = 1;
                    break;
                }
        }
        if (!found) {
            ComplLast = NULL;
            ComplNext = NULL;
        }
        ComplIsDCC = 0;
    }
    if (CheckServer(curr_scr_win->server)) {
        void *last = server_list[curr_scr_win->server].compl_last;
        void *next = server_list[curr_scr_win->server].compl_next;
        ChannelList *cchan = server_list[curr_scr_win->server].compl_channel;
        int lastok = !last, nextok = !next, chanok = !cchan;

        for (chan_p = server_list[curr_scr_win->server].chan_list; chan_p;
             chan_p = chan_p->next) {
            if (chan_p == cchan) chanok = 1;
            if ((void *) chan_p == next) nextok = 1;
            if ((void *) chan_p->channel == last) lastok = 1;
            for (nick_p = chan_p->nicks; nick_p; nick_p = nick_p->next) {
                if ((void *) nick_p == next) nextok = 1;
                if ((void *) nick_p->nick == last) lastok = 1;
            }
        }
        if (!lastok || !nextok || !chanok) {
            server_list[curr_scr_win->server].compl_last = NULL;
            server_list[curr_scr_win->server].compl_next = NULL;
            server_list[curr_scr_win->server].compl_channel = NULL;
        }
    }
}


/* Change the right pointers to NULL if needed */
void FixCompl(void **last, void **next, char *completing, char *newcompl, int length)
{

    if (*last &&
        my_strnicmp(*last, newcompl, strlen(*last)) == 0 &&
        *(newcompl + strlen(newcompl) - 1) == '/')
    {
        *(newcompl + strlen(newcompl) - 1) = '\0';
    }
    if (!*last || my_stricmp(*last, newcompl))
{
        strmcpy(completing, newcompl, length + 1);
        *last = NULL;
        *next = NULL;
    }
}

/* Handle DCC chat completion */
int HandletabNextDCCChat(int argc, char argv[3][32], char *completing, char *newcompl, int length)
{
    if (IsCmdLine(argv[0], "m", 1) && *argv[1] == '=')
    {
        int i;
        char *p;
        DCC_list *dcc_p;

        FixCompl(&ComplLast, &ComplNext, completing, newcompl, length);

chat_begin:

        if (ComplNext) dcc_p = ComplNext;
        else dcc_p = ClientList;
        while (dcc_p) {
            if (!my_strnicmp(argv[1] + 1, dcc_p->user, strlen(completing)) &&
                (dcc_p->flags & DCC_TYPES) == DCC_CHAT)
            {
                break;
            }
            dcc_p = dcc_p->next;
        }
        if (!dcc_p) {
            if (ComplLast) {
                ComplLast = NULL;
                ComplNext = NULL;
                goto chat_begin;
            }
            else return(1);
        }
        for (i = 0; i < length; i++) input_backspace(' ', NULL);
        for (p = dcc_p->user; *p; p++) input_add_character(*p, NULL);
        ComplIsDCC = 1;
        ComplLast = dcc_p->user;
        if (dcc_p->next) ComplNext = dcc_p->next;
        else ComplNext = NULL;

        return(1);
    }
    return(0);
}

/* Handle DCC get completion */
int HandletabNextDCCGet(int argc, char argv[3][32], char *completing, char *newcompl, int length)
{
    if (argc == 3 && IsCmdLine(argv[0], "dc", 2) &&
        (!my_strnicmp(argv[1], "g", 1) || !my_strnicmp(argv[1], "ren", 3) ||
         !my_strnicmp(argv[1], "resu", 4) || !my_strnicmp(argv[1], "reg", 3)))
    {
        int i;
        char *p;
        DCC_list *dcc_p;

        FixCompl(&ComplLast, &ComplNext, completing, newcompl, length);

get_begin:
        if (ComplNext) dcc_p = ComplNext;
        else dcc_p = ClientList;
        while (dcc_p) {
            if (!my_stricmp(argv[2], dcc_p->user) &&
                (dcc_p->flags & DCC_TYPES) == DCC_FILEREAD &&
                !my_strnicmp(dcc_p->description, completing, strlen(completing)))
            {
                break;
            }
            dcc_p = dcc_p->next;
        }
        if (!dcc_p) {
            if (ComplLast) {
                ComplLast = NULL;
                ComplNext = NULL;
                goto get_begin;
            }
            else return(1);
        }
        for (i = 0; i < length; i++)input_backspace(' ', NULL);
        for (p = dcc_p->description; *p; p++) input_add_character(*p, NULL);
        ComplIsDCC = 1;
        ComplLast = dcc_p->description;
        if (dcc_p->next) ComplNext = dcc_p->next;
        else ComplNext = NULL;

        return(1);
    }
    return(0);
}

/* Handle DCC send completion */
int HandletabNextDCCSend(int argc, char argv[3][32], char *completing, char *newcompl, int length)
{
    unsigned minpos = current_screen->inputdata.buffer.minpos;
    char *min_pos = &current_screen->inputdata.buffer.buf[minpos];

    if ((argc == 3 && IsCmdLine(argv[0], "dc", 2) &&
         !my_strnicmp(argv[1], "se", 2)) ||
        (argc >= 2 && IsCmdLine(argv[0], "cdc", 3) &&
         !my_strnicmp(argv[1], "sen", 3) && !strchr(min_pos, ',')) ||
        (argc >= 1 && IsCmdLine(argv[0], "loa", 3)) ||
	(argc == 2 && IsCmdLine(argv[0], "set", 3) &&
         !my_stricmp(argv[1], "away_file") ||
         !my_stricmp(argv[1], "help_path") ||
         !my_stricmp(argv[1], "history_file") ||
         !my_stricmp(argv[1], "load_path") ||
         !my_stricmp(argv[1], "logfile") ||
         !my_stricmp(argv[1], "xterm_path")) ||
        (argc == 2 && IsCmdLine(argv[0], "win", 3) &&
         !my_stricmp(argv[1], "logfile")))
    {
        int i;
        char *p;
        char dir[191] = "", file[63] = "", root[191] = "";
        static char buffer[256];
        char filepath[256] = "";
        int j, n;
        struct dirent **dir_list;
        struct stat stf;

        FixCompl(&ComplLast, &ComplNext, completing, newcompl, length);

send_begin:
        p = strrchr(completing, '/');
        if (p) {
            if (p == completing) *dir = '/';
            else {
                strmcpy(dir, completing, sizeof(dir));
                if ((size_t) (p - completing) < sizeof(dir)) dir[p - completing] = '\0';
                strmcpy(filepath, dir, sizeof(filepath));
            }
            strmcpy(file, p + 1, sizeof(file));
        }
        else strmcpy(file, completing, sizeof(file));
        if (!(*dir)) {
            if (CdccUlDir) strmcpy(root, CdccUlDir, sizeof(root));
            else {
                getcwd(root, sizeof(root));
                if (!(*root)) strcpy(root, ".");
            }
            n = scandir(root, &dir_list, NULL, alphasort);
            strmcpy(filepath, root, sizeof(filepath));
        }
        else if (*dir == '~') {
            p = expand_twiddle(dir);
            if (p) {
                n = scandir(p, &dir_list, NULL, alphasort);
                strmcpy(filepath, p, sizeof(filepath));
                new_free(&p);
            }
            else {
                n = scandir(dir, &dir_list, NULL, alphasort);
                strmcpy(filepath, dir, sizeof(filepath));
            }
        }
        else {
            if (*dir != '/' && CdccUlDir) {
                strmcpy(root, CdccUlDir, sizeof(root));
                strmcat(root, "/", sizeof(root) - 1);
                strmcat(root, dir, sizeof(root) - 1);
            }
            else strmcpy(root, dir, sizeof(root));
            n = scandir(root, &dir_list, NULL, alphasort);
            strmcpy(filepath, root, sizeof(filepath));
        }
        if (n < 0) return(1);
        j = 2;		/* skip . and .. */
        if (ComplLast) {
            p = strrchr(ComplLast, '/');
            if (p) p++;
            else p = ComplLast;
            while (j < n - 1 && strcmp(dir_list[j]->d_name, p)) j++;
            j++;
        }
        while (j < n) {
            if (!strncmp(dir_list[j]->d_name, file, strlen(file))) {
                for (i = 0; i < length; i++) input_backspace(' ', NULL);
                for (p = dir; *p; p++) input_add_character(*p, NULL);
                strmcpy(buffer, dir, sizeof(buffer));
                if (p != dir && *(p - 1) != '/') {
                    input_add_character('/', NULL);
                    strmcat(buffer, "/", sizeof(buffer) - 1);
                }
                for (p = dir_list[j]->d_name; *p; p++) input_add_character(*p, NULL);
                strmcat(buffer, dir_list[j]->d_name, sizeof(buffer) - 1);
                strmcat(filepath, "/", sizeof(filepath) - 1);
                strmcat(filepath, dir_list[j]->d_name, sizeof(filepath) - 1);
                if (stat(filepath, &stf) == 0 && S_ISDIR(stf.st_mode))
                    input_add_character('/', NULL);
                ComplLast = buffer;
                break;
            }
            j++;
        }
        for (i = 0; i < n; i++) free(dir_list[i]);
        if (j == n) {
            if (ComplLast) {
                ComplLast = NULL;
                goto send_begin;
            }
        }

        return(1);
    }
    return(0);
}

/* Handle commands completion */
int HandletabNextCommand(int argc, char argv[3][32], char *completing, char *newcompl, int length)
{
    unsigned minpos = current_screen->inputdata.buffer.minpos;
    char *min_pos = &current_screen->inputdata.buffer.buf[minpos];
    char *cmdchars;

    if (!(cmdchars = get_string_var(CMDCHARS_VAR)))
        cmdchars = DEFAULT_CMDCHARS;

    if ((argc == 0 && *min_pos == *cmdchars) ||
        IsCmdLine(argv[0], "he", 2))
    {
        int i;
        char *p;
        IrcCommand *command_p;

        FixCompl(&ComplLast, &ComplNext, completing, newcompl, length);

command_begin:
        if (ComplNext) command_p = ComplNext;
        else command_p = &irc_command[1];	/* skip "" */
        while (command_p->name) {
            if (!my_strnicmp(command_p->name, completing, strlen(completing)))
            {
                for (i = 0; i < length; i++) input_backspace(' ', NULL);
                for (p = command_p->name; *p; p++) input_add_character(*p, NULL);
                ComplLast = command_p->name;
                break;
            }
            command_p++;
        }
        if (!command_p->name) {
            if (ComplLast) {
                ComplLast = NULL;
	        ComplNext = NULL;
                goto command_begin;
            }
        }
        else ComplNext = command_p + 1;

        return(1);
    }
    return(0);
}

/* Handle variables completion */
int HandletabNextVariable(int argc, char argv[3][32], char *completing, char *newcompl, int length)
{
    if (argc == 1 && IsCmdLine(argv[0], "set", 3))
    {
        int i;
        char *p;
        IrcVariable *variable_p;

        FixCompl(&ComplLast, &ComplNext, completing, newcompl, length);

variable_begin:
        if (ComplNext) variable_p = ComplNext;
	else variable_p = irc_variable;
        while (variable_p->name) {
            if (!my_strnicmp(variable_p->name, completing, strlen(completing)))
            {
                for (i = 0; i < length; i++) input_backspace(' ', NULL);
                for (p = variable_p->name; *p; p++) input_add_character(*p, NULL);
                ComplLast = variable_p->name;
                break;
            }
            variable_p++;
        }
        if (!variable_p->name) {
            if (ComplLast) {
                ComplLast = NULL;
	        ComplNext = NULL;
                goto variable_begin;
            }
        }
        else ComplNext = variable_p + 1;

        return(1);
    }
    return(0);
}

/* Handle channel completion */
int HandletabNextChannel(int argc, char argv[3][32], char *completing, char *newcompl, int length)
{
    if (!CheckServer(curr_scr_win->server)) return(0);

    /* An @-prefixed nick address is never a channel.  Bail before FixCompl:
     * channel and nick completion share compl_last/compl_next, and the nick
     * handler strips the @ before matching (it stores the bare nick).  If we
     * let the channel handler run FixCompl on the raw "@nick" here, it never
     * matches the stored bare nick, so it resets the cycle state on every Tab
     * and @-completion can't advance past the first match. */
    if (*newcompl == '@') return(0);

    FixCompl(&server_list[curr_scr_win->server].compl_last,
             &server_list[curr_scr_win->server].compl_next,
             completing, newcompl, length);

    if (is_channel(completing))
    {
        int i;
        char *p;
        ChannelList *channel_p;

channel_begin:
        if (server_list[curr_scr_win->server].compl_next)
            channel_p = server_list[curr_scr_win->server].compl_next;
        else
            channel_p = server_list[curr_scr_win->server].chan_list;
        while (channel_p && my_strnicmp(completing, channel_p->channel, strlen(completing)))
            channel_p = channel_p->next;
        if (!channel_p) {
            if (server_list[curr_scr_win->server].compl_last)
            {
                server_list[curr_scr_win->server].compl_last = NULL;
                server_list[curr_scr_win->server].compl_next = NULL;
                goto channel_begin;
            }
            else return(1);
        }
        for (i = 0; i < length; i++) input_backspace(' ', NULL);
        for (p = channel_p->channel; *p; p++) input_add_character(*p, NULL);

        server_list[curr_scr_win->server].compl_last = channel_p->channel;
        server_list[curr_scr_win->server].compl_next = channel_p->next;

        return(1);
    }
    return(0);
}

/* Handle nick completion */
int HandletabNextNick(int argc, char argv[3][32], char *completing, char *newcompl, int length)
{
    int i;
    int channel_count = 0;
    int at_prefix = 0;
    char *p;
    char *match_str;
    char *fixnewcompl = newcompl;
    ChannelList *channel_p = NULL;
    NickList *nick_p;

    if (!CheckServer(curr_scr_win->server)) return(0);

    /* strip @ prefix so FixCompl matches compl_last (bare nick) */
    if (*newcompl == '@') {
        fixnewcompl = newcompl + 1;
        at_prefix = 1;
    }

    FixCompl(&server_list[curr_scr_win->server].compl_last,
             &server_list[curr_scr_win->server].compl_next,
             completing, fixnewcompl, at_prefix ? length - 1 : length);

    match_str = completing;

    channel_p = server_list[curr_scr_win->server].chan_list;
    while (channel_p) {
        channel_count++;
        channel_p = channel_p->next;
    }

nick_begin:
    if (!server_list[curr_scr_win->server].compl_last) {
        p = get_channel_by_refnum(0);
        server_list[curr_scr_win->server].compl_count = 0;
        if (p) channel_p = lookup_channel(p, from_server, 0);
        else channel_p = server_list[curr_scr_win->server].chan_list;
        if (!channel_p) return(0); /* not on any channels */

        server_list[curr_scr_win->server].compl_channel = channel_p;
    }
    else {
        channel_p = server_list[curr_scr_win->server].compl_channel;
    }

next_channel:
    while (channel_p && (server_list[curr_scr_win->server].compl_count < channel_count)) {
        if (server_list[curr_scr_win->server].compl_next)
            nick_p = server_list[curr_scr_win->server].compl_next;
        else
            nick_p = channel_p->nicks;

        while (nick_p) {
            if (!my_strnicmp(nick_p->nick, match_str, strlen(match_str))) {
                if (IsCmdLine(argv[0], "op", 2)) {
                    if (!nick_p->chanop)
                        break;
                }
                else if (IsCmdLine(argv[0], "dop", 3)) {
                    if (nick_p->chanop)
                        break;
                }
                else if (IsCmdLine(argv[0], "vo", 2)) {
                    if (!nick_p->hasvoice)
                        break;
                }
                else if (IsCmdLine(argv[0], "dv", 2)) {
                    if (nick_p->hasvoice)
                        break;
                }
                else if (IsCmdLine(argv[0], "hop", 3)) {
                    if (!nick_p->halfop)
                        break;
                }
                else if (IsCmdLine(argv[0], "dh", 2)) {
                    if (nick_p->halfop)
                        break;
                }
                else
                    break;
            }
            nick_p = nick_p->next;
        }
        if (nick_p) {
            for (i = 0; i < length; i++) input_backspace(' ', NULL);
            if (at_prefix)
                input_add_character('@', NULL);
            for (p = nick_p->nick; *p; p++) input_add_character(*p, NULL);
            server_list[curr_scr_win->server].compl_last = nick_p->nick;
            if (nick_p->next)
                server_list[curr_scr_win->server].compl_next = nick_p->next;
            else {
                channel_p = channel_p->next;
                server_list[curr_scr_win->server].compl_channel = channel_p;
                server_list[curr_scr_win->server].compl_next = NULL;
                server_list[curr_scr_win->server].compl_count++;
            }
            return(1);
        }
        channel_p = channel_p->next;
        server_list[curr_scr_win->server].compl_next = NULL;
        server_list[curr_scr_win->server].compl_count++;
    }
    /* if we started at chan_list compl_count will equal
       channel_count, skipping this */
    if (server_list[curr_scr_win->server].compl_count < channel_count) {
        channel_p = server_list[curr_scr_win->server].chan_list;
        goto next_channel;
    }
    /* we've had a match, find it again */
    if (server_list[curr_scr_win->server].compl_last) {
        server_list[curr_scr_win->server].compl_last = NULL;
        goto nick_begin;
    }
    return(1);
}

/* Insert next relevant nick/file when tab is pressed */
void HandleTabNext(u_int key, char *ptr)
{
    int i, length, argc;
    unsigned pos, minpos;
    char argv[3][32] = { { 0 }, { 0 }, { 0 } };
    char *p, *newcompl = NULL;
    char *cur_pos, *min_pos, *cmdchars;
    static char completing[mybufsize / 2 + 1];

    if (!(cmdchars = get_string_var(CMDCHARS_VAR))) cmdchars = DEFAULT_CMDCHARS;
    pos = current_screen->inputdata.buffer.pos;
    minpos = current_screen->inputdata.buffer.minpos;
    cur_pos = &current_screen->inputdata.buffer.buf[pos];
    min_pos = &current_screen->inputdata.buffer.buf[minpos];
    if (!(*min_pos) || (IsCmdLine(min_pos, "msg ", 4) && key != 20)) {
        if (CheckServer(from_server)) {
            if (!server_list[from_server].nickcur)
                server_list[from_server].nickcur = server_list[from_server].nicklist;
            else NickNext();
            InsertTabNick();
        }
        return;
    }
    p = cur_pos - 1;    /* at string to complete */
    length = argc = 0;
    while (!isspace(*p) && *p != ',' && *p != '=' &&
           (strchr(cmdchars, *min_pos) ? p >= min_pos + 1 : p >= min_pos)) {   
        p--;            /* walk left until white-space, beginning of line, */
        length++;	/* comma, or / if it's the first character */
    }
    p++;                /* back to beginning */
    length = length > sizeof(completing) - 1 ? sizeof(completing) - 1 : length;
    newcompl = p;
    p--;
    i = 0;	/* in space? */
    while (p >= min_pos) {
        if (isspace(*p--)) {
            if (!i) argc++;
            i = 1;
        }
        else i = 0;
    }
    sscanf(min_pos, "%31s %31s %31s", argv[0], argv[1], argv[2]);

    ValidateComplState();
    if (HandletabNextDCCChat(argc, argv, completing, newcompl, length))
        return;
    if (HandletabNextDCCGet(argc, argv, completing, newcompl, length))
        return;
    if (HandletabNextDCCSend(argc, argv, completing, newcompl, length))
        return;
    if (HandletabNextCommand(argc, argv, completing, newcompl, length))
        return;
    if (HandletabNextVariable(argc, argv, completing, newcompl, length))
        return;
    if (HandletabNextChannel(argc, argv, completing, newcompl, length))
        return;
    HandletabNextNick(argc, argv, completing, newcompl, length);
}

/* Handles alt-i (prev nick in nick list) */
void HandleTabPrev(u_int u, char* c) {
    int curserv=from_server;
    struct nicks *tmpnick;

    if (CheckServer(curserv) && server_list[curserv].nicklist) {
        if (server_list[curserv].nickcur==server_list[curserv].nicklist) {
            for (tmpnick=(server_list[curserv].nicklist)->next;tmpnick && tmpnick->next;)
                tmpnick=tmpnick->next;
        }
        else {
            for (tmpnick=server_list[curserv].nicklist;
                 tmpnick && tmpnick->next!=server_list[curserv].nickcur;)
                tmpnick=tmpnick->next;
        }
        if (tmpnick) server_list[curserv].nickcur=tmpnick;
        InsertTabNick();
    }
}

/* Handles end of bans reply */
void EndOfBans(char *channel, int server)
{
    ChannelList *chan;

    if (server_list[server].SZUnban>2) server_list[server].SZUnban--;
    else server_list[server].SZUnban=0;
    chan=lookup_channel(channel,server,0);
    if (!chan) return;
    if (!chan->gotbans) chan->gotbans=1;
    if (chan->gotbans && chan->gotwho) PrintSynch(chan);
}

/* Handles received notice */
int HandleNotice(char *nick, char *notice, char *userhost, int print, char *to, int *iscrypted)
{
    int  isme;
    int  hooked = 1;
    int  savemessage = 0;
    char *tmp;
    char *wallop;
    char *wallchan = NULL;
    char tmpbuf[mybufsize / 2];
#ifdef CELECOSM
    char tmpbuf1[mybufsize / 2];
#endif
    char tmpbuf2[mybufsize / 4];
#ifdef WANTANSI
    char nbuf[COLORIZED_NICK_LEN];
    char natbuf[mybufsize / 2];
    char *ntext;
#endif
    ChannelList *chan;
    ChannelList *foundchan = NULL;

    isme = !my_stricmp(to, get_server_nickname(parsing_server_index));
    strmcpy(tmpbuf, notice, mybufsize/16);
    upper(tmpbuf);
    wallop = strstr(tmpbuf,"WALL");
    if (wallop) wallchan = index(tmpbuf, '#');
    else if (!strncmp(to, "@#", 2)) {
        wallop = to;
        wallchan = to + 1;
    }
    if (wallop && wallchan && wallchan - wallop < 32) {
        wallchan++;
        tmp = tmpbuf2;
        *tmp ++= '#';
        for (wallop = wallchan; *wallop && *wallop != ' ' &&
             wallop - wallchan < 32; wallop++) {
            *tmp ++= *wallop;
            *tmp = '\0';
            if ((chan = lookup_channel(tmpbuf2, parsing_server_index, CHAN_NOUNLINK)))
                foundchan = chan;
        }
        if (foundchan) {
            save_message_from();
            message_from(foundchan->channel, LOG_NOTICE);
            savemessage = 1;
        }
    }
	*iscrypted = DecryptMessage(notice,to);
    /* Check for invite notices which might hold key */
    if (!print) {
        if (!strncmp(notice, "You have been ctcp invited to ", 30)) AddJoinKey(1, notice);
        else if (!strncmp(notice, "Use channel key ", 16)) AddJoinKey(2, notice);
        else if (!strncmp(notice, "Channel key for ", 17)) AddJoinKey(3, notice);
        else if (!strncmp(notice, "Ctcp-inviting you to ", 22)) AddJoinKey(4, notice);
        else if (!strncmp(notice, "The channel ", 12)) AddJoinKey(5, notice);
#ifdef HAVE_GMP
        else if (!strncmp(notice, "DH1080_FINISH ", 14) && to && !is_channel(to)) {
            FishAddRemoteKey(nick, notice);
            return(0);
        }
        else if (!strncmp(notice, "DH1080_INIT ", 12) && to && !is_channel(to)) {
            FishAddRemoteKey(nick, notice);
            return(0);
        }
#endif /* HAVE_GMP */
    }
    if (!foundchan
#ifndef LITE
        || (foundchan && do_hook(CHANNEL_WALLOP_LIST, "%s %s %s", foundchan->channel,
                                 nick, (wallchan == to + 2) ? notice : notice + (wallop - tmpbuf + 1)))
#endif
       ) {
        if (foundchan || (!foundchan && !print)) hooked = 0;
        if (print) {
            char *stampbuf = TimeStamp(2);
            char *cstr = empty_string;

            if (*iscrypted == 2) cstr = "[*]";
            else if (*iscrypted) cstr = "[!]";

#ifdef WANTANSI
            ntext = colorize_at_nicks(notice, natbuf, sizeof(natbuf));
#ifdef CELECOSM
            if (ExtMes && userhost)
                ColorUserHost(userhost, CmdsColors[COLNOTICE].color6, tmpbuf2, 1);
            else *tmpbuf2 = '\0';
            snprintf(tmpbuf, sizeof(tmpbuf), "%s-%s", CmdsColors[COLNOTICE].color5, Colors[COLOFF]);
            snprintf(tmpbuf1, sizeof(tmpbuf1), "%s%s%s%s%s%s%s%s", tmpbuf,
                    CmdsColors[COLNOTICE].color1, colorize_nick(nick, nbuf, sizeof(nbuf)), Colors[COLOFF],
                    isme ? "" : ":", isme ? "" : to, tmpbuf2, tmpbuf);
            put_it("%s%s%s %s%s%s", cstr, stampbuf,
                    tmpbuf1, CmdsColors[COLNOTICE].color3, ntext, Colors[COLOFF]);
#else  /* CELECOSM */
            snprintf(tmpbuf, sizeof(tmpbuf), "%s-%s", CmdsColors[COLNOTICE].color5, Colors[COLOFF]);
            snprintf(tmpbuf2, sizeof(tmpbuf2), "%s%s%s%s", tmpbuf,
                    CmdsColors[COLNOTICE].color1, colorize_nick(nick, nbuf, sizeof(nbuf)), Colors[COLOFF]);
            put_it("%s%s%s%s%s%s %s%s%s", cstr, stampbuf,
                   tmpbuf2, isme ? "" : ":", isme ? "" : to, tmpbuf,
                   CmdsColors[COLNOTICE].color3, ntext, Colors[COLOFF]);
#endif /* CELECOSM */
#else  /* WANTANSI */
            put_it("%s%s-%s%s%s- %s", cstr, stampbuf,
                    nick, isme ? "" : ":", isme ? "" : to, notice);
#endif /* WANTANSI */
        }
    }
    snprintf(tmpbuf, sizeof(tmpbuf), "-%s%s%s- %s", nick, isme ? "" : ":", isme ? "" : to, notice);
    malloc_strcpy(&(server_list[from_server].LastNotice), tmpbuf);
    if (!print && (away_set || LogOn))
        AwaySave(server_list[from_server].LastNotice, SAVENOTICE);
    SendNotification(NOTIFYNOTICE, tmpbuf);
    if (savemessage) restore_message_from();
    return(!hooked);
}

/* Handles closed connections from server */
void HandleClosedConn(int server, char *reason)
{
    if (away_set || LogOn) AwaySave(reason,SAVESERVER);
}

#ifdef EXTRA_STUFF
/* Handles on the fly renaming of files */
void HandleRename(char **dccstuff)
{
    char tmpbuf[mybufsize/8];

    if (RenameFiles) {
        FixName(tmpbuf,sizeof(tmpbuf));
        new_free(dccstuff);
        malloc_strcpy(dccstuff,tmpbuf);
    }
}
#endif

/* Handles flooding */
void HandleFlood(char *nick, char *userhost, char *target, char *ignoretype)
{
    char tmpbuf1[mybufsize/4];
    char tmpbuf2[mybufsize/4];
#ifdef WANTANSI
    char nbuf[COLORIZED_NICK_LEN];
#endif
    struct friends *tmpfriend;
    int showtarget = target && my_stricmp(target, get_server_nickname(parsing_server_index));

    if (!userhost) return;
    snprintf(tmpbuf1,sizeof(tmpbuf1),"%s!%s",nick,userhost);
    tmpfriend=CheckUsers(tmpbuf1,NULL);
    if (!tmpfriend || !((tmpfriend->privs)&FLNOFLOOD)) {
#ifdef WANTANSI
        ColorUserHost(userhost,CmdsColors[COLWARNING].color3,tmpbuf2,1);
        snprintf(tmpbuf1,sizeof(tmpbuf1),"%s%s flooding%s detected from %s%s%s %s%s%s",
                CmdsColors[COLWARNING].color1,ignoretype,Colors[COLOFF],
                CmdsColors[COLWARNING].color2,colorize_nick(nick, nbuf, sizeof(nbuf)),Colors[COLOFF],tmpbuf2,
		showtarget?" to ":"",showtarget?target:"");
#else
        snprintf(tmpbuf1,sizeof(tmpbuf1),"%c%s flooding%c detected from %s (%s)%s%s",
                bold,ignoretype,bold,nick,userhost,showtarget?" to ":"",showtarget?target:"");
#endif
        if (away_set || LogOn) AwaySave(tmpbuf1,SAVEFLOOD);
        if (FloodProt) {
            say("%s",tmpbuf1);
            snprintf(tmpbuf1,sizeof(tmpbuf1),"%s %s",userhost,ignoretype);
            snprintf(tmpbuf2,sizeof(tmpbuf2),"%d",IgnoreTime);
            ignore(NULL,tmpbuf1,tmpbuf2);
            snprintf(tmpbuf1,sizeof(tmpbuf1),"-INV %d IGNORE %s NONE",IgnoreTime,userhost);
            timercmd("TIMER",tmpbuf1,NULL);
        }
    }
}

#ifdef EXTRAS
/* Locks channel mode */
void ModeLocked(char *command, char *args, char *subargs)
{
    int first=1;
    char *mode=(char *) 0;
    char *tmpchannel=(char *) 0;
    ChannelList *chan;
    WhowasChanList *whowas;

    tmpchannel=new_next_arg(args,&args);
    mode=new_next_arg(args,&args);
    if (tmpchannel && mode) {
        for (chan=server_list[curr_scr_win->server].chan_list;chan;chan=chan->next) {
            if (CheckChannel(chan->channel,tmpchannel)) {
                malloc_strcpy(&(chan->modelock),mode);
                CheckLock(chan->channel,curr_scr_win->server,chan);
                say("Mode %s is now locked for channel %s",mode,chan->channel);
            }
        }
    }
    else {
        for (chan=server_list[curr_scr_win->server].chan_list;chan;chan=chan->next) {
            if (chan->modelock) {
                if (first) {
                    say("%-25.25s %s","Channel","mode");
                    first=0;
                }
                say("%-25.25s %s",chan->channel,chan->modelock);
            }
        }
        for (whowas=whowas_chan_list;whowas;whowas=whowas->next) {
            if (whowas->channellist->modelock) {
                if (first) {
                    say("%-25.25s %s","Channel","mode");
                    first=0;
                }
                say("%-25.25s %s",whowas->channellist->channel,
                     whowas->channellist->modelock);
            }
        }
        if (first) say("No channels are mode locked");
    }
}

/* Checks if there is a need to put lock mode back */
void CheckLock(char *channel, int server, ChannelList *tmpchan)
{
    int  plus;
    int  count;
    char *mode;
    char *lockmode;
    char *tmpmode;
    char *tmplmode;
    char *inmode;
    char tmpbuf1[mybufsize/8];
    char tmpbuf2[mybufsize/8];
    ChannelList *chan;

    if (!tmpchan) chan=lookup_channel(channel,server,0);
    else chan=tmpchan;
    *tmpbuf1='\0';
    plus=0;
    if (chan && chan->modelock) {
        mode=recreate_mode(chan);
        lockmode=chan->modelock;
        while (*lockmode) {
            if (*lockmode=='+') plus=1;
            else if (*lockmode=='-') plus=0;
            else {
                inmode=strchr(mode,*lockmode);
                if (!plus && inmode) {
                    if (*lockmode!='k') {
                        snprintf(tmpbuf2,sizeof(tmpbuf2),"-%c",*lockmode);
                        strmcat(tmpbuf1,tmpbuf2,sizeof(tmpbuf1) - 1);
                    }
                    else ClearKey(NULL,channel,NULL);
                }
                if (plus && !inmode) {
                    if (*lockmode!='l') {
                        snprintf(tmpbuf2,sizeof(tmpbuf2),"+%c",*lockmode);
                        strmcat(tmpbuf1,tmpbuf2,sizeof(tmpbuf1) - 1);
                    }
                    else {
                        tmpmode=lockmode;
                        while (*tmpmode && *tmpmode!=' ') tmpmode++;
                        if (*tmpmode==' ') tmpmode++;
                        snprintf(tmpbuf2,sizeof(tmpbuf2),"+l %s",tmpmode);
                        strmcat(tmpbuf1,tmpbuf2,sizeof(tmpbuf1) - 1);
                    }
                }
                if (plus && *lockmode=='l' && inmode) {
                    tmpmode=mode;
                    count=1;
                    while (*tmpmode!='l') {
                        if (*tmpmode=='l' || *tmpmode=='k') count++;
                        tmpmode++;
                    }
                    tmpmode=mode;
                    while (count) {
                        while (*tmpmode!=' ') tmpmode++;
                        tmpmode++;
                        count--;
                    }
                    tmplmode=lockmode;
                    while (*tmplmode!=' ') tmplmode++;
                    if (*tmplmode==' ') tmplmode++;
                    inmode=tmplmode;
                    while (*tmplmode==*tmpmode) {
                        tmplmode++;
                        tmpmode++;
                    }
                    if (*tmplmode && *tmplmode!=*tmpmode) {
                        snprintf(tmpbuf2,sizeof(tmpbuf2),"+l %s",inmode);
                        strmcat(tmpbuf1,tmpbuf2,sizeof(tmpbuf1) - 1);
                    }
                }
            }
            lockmode++;
            if (*lockmode==' ') break;
        }
        if (chan && HAS_OPS(chan->status) && tmpbuf1[0])
            send_to_server("MODE %s %s",channel,tmpbuf1);
    }
}
#endif

/* Handles end of who reply */
void HandleEndOfWho(char *channel, int server)
{
    ChannelList *chan;

    if (!(chan=lookup_channel(channel,server,0))) return;
    if (!chan->gotwho) chan->gotwho=1;
    if (chan->gotwho && chan->gotbans) PrintSynch(chan);
}

/* Toggles CTCP cloaking on/off */
void CTCPCloakingToggle(char *command, char *args, char *subargs)
{
    if (*args) {
        if (!my_stricmp(args,"ON")) CTCPCloaking=1;
        else if (!my_stricmp(args,"HIDE")) CTCPCloaking=2;
        else if (!my_stricmp(args,"OFF")) CTCPCloaking=0;
        else {
            PrintUsage("CTCPCLOAK on/off/hide");
            return;
        }
    }
    if (CTCPCloaking==1) PrintSetting("CTCP cloaking","ON",empty_string,empty_string);
    else if (CTCPCloaking==2) PrintSetting("CTCP cloaking","HIDE",empty_string,empty_string);
    else PrintSetting("CTCP cloaking","OFF",empty_string,empty_string);
    update_all_status(0);
}

void Check4WordKick(char *line, NickList *joiner, int privs, ChannelList *chan)
{
    char *reason;
    struct words *tmpword;

    if (chan && HAS_OPS(chan->status) && !(privs & FLNOFLOOD) && joiner &&
        (chan->KickOps || !(joiner->chanop)) && (tmpword = CheckLine(chan->channel, line))) {
        reason = tmpword->reason;
        if (joiner->userhost && tmpword->ban) {
            BanIt(chan->channel, joiner->nick, joiner->userhost, 1, chan, tmpword->bantime);
        }
#ifdef CELE
        send_to_server("KICK %s %s :%s %s", chan->channel, joiner->nick, reason, CelerityL);
#else  /* CELE */
        send_to_server("KICK %s %s :%s", chan->channel, joiner->nick, reason);
#endif /* CELE */
    }
}

/* Compare function for list.c */
int AddFirst(List *element, List *toadd)
{
    return(1);
}

/* This adds ban to ban list */
int AddBan(char *ban, char *channel, int server, char *nick, int exception, time_t when, ChannelList *tmpchan)
{
    ChannelList *chan;
    struct bans *tmpban;

    if (channel && tmpchan) chan=tmpchan;
    else chan=lookup_channel(channel,server,0);
    if (chan) {
        for (tmpban=chan->banlist;tmpban;tmpban=tmpban->next)
            if (tmpban->exception==exception && !strcmp(ban,tmpban->ban))
                break;
        if (tmpban) return(0);
        tmpban=(struct bans *) new_malloc(sizeof(struct bans));
        tmpban->ban=(char *) 0;
        tmpban->who=(char *) 0;
        malloc_strcpy(&(tmpban->ban),ban);
        if (nick) malloc_strcpy(&(tmpban->who),nick);
        tmpban->exception=exception;
        tmpban->when=when;
        tmpban->next=NULL;
        add_to_list_ext((List **) &(chan->banlist),(List *) tmpban,
                        (int (*) _((List *, List *))) AddFirst);
    }
    return(1);
}

/* Invalidate ban pager state if it walks the ban list of given channel */
static void InvalidateBanPager(ChannelList *chan)
{
    struct bans *b;

    if (!tmpbn || !chan) return;
    for (b=chan->banlist;b;b=b->next)
        if (b==tmpbn) {
            tmpbn=NULL;
            tmpbanlist=NULL;
            return;
        }
}

/* This removes ban from ban list */
int RemoveBan(char *ban, int exception, ChannelList *chan)
{
    struct bans *tmpban=NULL;
    struct bans *tmpbanprev=NULL;

    if (!chan) return(1);
    InvalidateBanPager(chan);
    if (chan) {
        for (tmpban=chan->banlist;tmpban;tmpban=tmpban->next) {
            if (tmpban->exception==exception && !strcmp(ban,tmpban->ban))
                break;
            tmpbanprev=tmpban;
        }
        if (tmpban) {
            if (tmpbanprev) tmpbanprev->next=tmpban->next;
            else chan->banlist=tmpban->next;
        }
    }
    if (tmpban) {
        new_free(&(tmpban->ban));
        new_free(&(tmpban->who));
        new_free(&tmpban);
        return(1);
    }
    return(0);
}

/* This really unbans user */
void UnbanIt(char *pattern, char *channel, int server)
{
    int  count=0;
    int  max=get_int_var(MAX_MODES_VAR);
    char *banmodes=(char *) 0;
    char tmpbuf[mybufsize/2];
    char modebuf[mybufsize/32];
    ChannelList *chan;
    struct bans *tmpban;

    chan=lookup_channel(channel,server,0);
    if (!chan) return;
    strcpy(modebuf,"-bbbbbbbb");
    for (tmpban=chan->banlist;tmpban;tmpban=tmpban->next) {
        if (tmpban->exception) continue;
        if (wild_match(pattern,tmpban->ban) || wild_match(tmpban->ban,pattern)) {
            snprintf(tmpbuf,sizeof(tmpbuf)," %s",tmpban->ban);
            malloc_strcat(&banmodes,tmpbuf);
            count++;
        }
        if (count==max) {
            modebuf[count+1]='\0';
            send_to_server("MODE %s %s %s",channel,modebuf,banmodes);
            new_free(&banmodes);
            count=0;
        }
    }
    if (count) {
        modebuf[count+1]='\0';
        send_to_server("MODE %s %s %s",channel,modebuf,banmodes);
        new_free(&banmodes);
    }
}

/* Shows all bans and asks which one you wanna remove */
void TBan(char *command, char *args, char *subargs)
{
    char *channel;
    char tmpbuf[mybufsize/4];
    ChannelList *chan;

    if ((channel=new_next_arg(args,&args))) {
        if (is_channel(channel)) strmcpy(tmpbuf,channel,sizeof(tmpbuf));
        else snprintf(tmpbuf,sizeof(tmpbuf),"#%s",channel);
        channel=tmpbuf;
    }
    else if (!(channel=get_channel_by_refnum(0))) {
        NoWindowChannel();
        return;
    }
    if (!(chan=lookup_channel(channel,from_server,0))) {
        say("You are not on channel %s",channel);
        return;
    }
    if (chan && HAS_OPS(chan->status)) {
        if (!(chan->banlist)) {
            say("There are no bans on channel %s",channel);
            return;
        }
        tmpbanlist=chan->banlist;
        tmpbn=tmpbanlist;
        listcount=0;
        ListBansPage(chan->channel);
    }
    else NotChanOp(chan->channel);
}

/* Check if ban still exists on given channel */
int CheckBanExists(char *channel)
{
    if (!tmpbn) return(0);
    return(1);
}

/* Lists one page of bans list */
void ListBansPage(char *line)
{
    int count=1;

    if (!CheckBanExists(line)) {
        say("Channel %s data changed, aborting",line);
        return;
    }
    while (count<curr_scr_win->display_size && tmpbanlist) {
        if (!(tmpbanlist->exception)) {
            count++;
            if (!listcount) say("Listing all bans on channel %s",line);
            listcount++;
            if (tmpbanlist->who && tmpbanlist->when)
                say("#%-2d %s by %s %s",listcount,tmpbanlist->ban,tmpbanlist->who,
                        FormatTime(time((time_t *) 0)-tmpbanlist->when));
            else say("#%-2d %s",listcount,tmpbanlist->ban);
        }
        tmpbanlist=tmpbanlist->next;
    }
    if (!tmpbanlist) {
        if (listcount) {
            say("Total of %d bans",listcount);
            add_wait_prompt("Press ENTER to quit or filter (-2,4,6-8,10- or *) : ",ListBansPrompt,line,WAIT_PROMPT_LINE);
        }
        else say("There are no bans on channel %s",line);
    }
    else if (count>=curr_scr_win->display_size) add_wait_prompt("Press ENTER to quit or filter (-2,4,6-8,10- or *) : ",ListBansPrompt,line,WAIT_PROMPT_LINE);
}

/* This waits for line input */
void ListBansPrompt(char *stuff, char *line)
{
    int  max=get_int_var(MAX_MODES_VAR);
    int  count=0;
    int  number=0;
    char *banmodes=(char *) 0;
    char tmpbuf[mybufsize/2];
    char modebuf[mybufsize/32];

    if (line && *line) {
        if (!CheckBanExists(stuff)) {
            say("Channel %s no longer exists, aborting",stuff);
            return;
        }
        strcpy(modebuf,"-bbbbbbbb");
        for (tmpbanlist=tmpbn;tmpbanlist;tmpbanlist=tmpbanlist->next) {
            if (tmpbanlist->exception) continue;
            count++;
            if (matchmcommand(line,count)) {
                snprintf(tmpbuf,sizeof(tmpbuf)," %s",tmpbanlist->ban);
                malloc_strcat(&banmodes,tmpbuf);
                number++;
            }
            if (number==max) {
                modebuf[number+1]='\0';
                send_to_server("MODE %s %s %s",stuff,modebuf,banmodes);
                new_free(&banmodes);
                number=0;
            }
        }
        if (number) {
            modebuf[number+1]='\0';
            send_to_server("MODE %s %s %s",stuff,modebuf,banmodes);
            new_free(&banmodes);
        }
    }
    else if (tmpbanlist) ListBansPage(stuff);
}

/* Handles fake modes */
void HandleFakes(char *line, char *from, int server)
{
    char *tmpstr=(char *) 0;
    char *tmpnick=(char *) 0;
    char *tmpchan=(char *) 0;
    char *tmpwhat=(char *) 0;
    char *tmparg;
    char tmpbuf1[mybufsize/2];
#ifdef WANTANSI
    char tmpbuf2[mybufsize/2];
#endif
    ChannelList *chan;

    strmcpy(tmpbuf1,line,sizeof(tmpbuf1));
    tmparg=tmpbuf1;
    tmpstr=new_next_arg(tmparg,&tmparg);
    tmpstr=new_next_arg(tmparg,&tmparg);
    tmpstr=new_next_arg(tmparg,&tmparg);
    tmpstr=new_next_arg(tmparg,&tmparg);
    tmpnick=new_next_arg(tmparg,&tmparg);
    tmpstr=new_next_arg(tmparg,&tmparg);
    tmpchan=new_next_arg(tmparg,&tmparg);
    if (!tmpnick || !tmpchan) return;
    tmpwhat=tmparg;
    if (*tmpwhat) tmpwhat[strlen(tmpwhat)-1]='\0';
    for (chan=server_list[server].chan_list;chan;chan=chan->next)
        if (chan->ShowFakes && server==chan->server && !my_stricmp(tmpchan,chan->channel)) {
#ifdef WANTANSI
            snprintf(tmpbuf2,sizeof(tmpbuf2),"%sFake%s %s%s%s %sMODE%s %s",
                    CmdsColors[COLMODE].color6,Colors[COLOFF],
                    CmdsColors[COLMODE].color1,tmpnick,Colors[COLOFF],
                    CmdsColors[COLMODE].color5,Colors[COLOFF],
                    CmdsColors[COLMODE].color3);
            snprintf(tmpbuf1,sizeof(tmpbuf1),"%s%s%s \"%s%s%s\" from %s%s%s",
                    tmpbuf2,tmpchan,Colors[COLOFF],
                    CmdsColors[COLMODE].color4,tmpwhat,Colors[COLOFF],
                    CmdsColors[COLMODE].color2,from,Colors[COLOFF]);
#else
            snprintf(tmpbuf1,sizeof(tmpbuf1),"%cFake%c %s MODE %s %s from %s",
                    bold,bold,tmpnick,tmpchan,tmpwhat,from);
#endif
            say("%s",tmpbuf1);
            if (away_set || LogOn || (chan && chan->ChanLog)) {
                if (away_set || LogOn) AwaySave(tmpbuf1,SAVEFAKE);
                if (chan && chan->ChanLog) ChannelLogSave(tmpbuf1,chan);
            }
            return;
        }
}

#ifdef EXTRAS
/* Resets channel's lock mode */
void ModeUnlocked(char *command, char *args, char *subargs)
{
    char *channel;
    char tmpbuf[mybufsize/4];
    ChannelList *chan;

    if ((channel=new_next_arg(args,&args))) {
        if (is_channel(channel)) strmcpy(tmpbuf,channel,sizeof(tmpbuf));
        else snprintf(tmpbuf,sizeof(tmpbuf),"#%s",channel);
        channel=tmpbuf;
    }
    else if ((channel=get_channel_by_refnum(0))==NULL) {
        NoWindowChannel();
        return;
    }
    chan=lookup_channel(channel,curr_scr_win->server,0);
    if (!chan) {
        say("You're not on channel %s",channel);
        return;
    }
    if (chan->modelock) {
        say("Mode lock %s has been removed for channel %s",chan->modelock,channel);
        new_free(&(chan->modelock));
    }
}
#endif

#ifdef SCKICKS
/* Kicks nick with funny message */
void ScatterKick(char *command, char *args, char *subargs)
{
    int  number=0;
    int  kicked=0;
    char *channel;
    char *tmpnick=(char *) 0;
    char *tmpkick=(char *) 0;
    char *tmpcommand=(char *) 0;
    char *tmpstr;
    char *tmpstr1;
    char *comment;
    char tmpbuf1[mybufsize/2];
    char tmpbuf2[mybufsize/2];
    char tmpbuf3[mybufsize/2];
    NickList *joiner;

    channel=get_channel_by_refnum(0);
    if (channel) {
        if (NumberOfScatterKicks) {
            tmpkick=new_next_arg(args,&args);
            tmpnick=new_next_arg(args,&args);
            if (tmpnick && tmpkick) {
                if (is_chanop(channel,get_server_nickname(from_server))) {
                    number=atoi(tmpkick);
                    if (number>0 && number<=NumberOfScatterKicks) {
                        number--;
                        strmcpy(tmpbuf1,PickScatterKick(number),sizeof(tmpbuf1));
                        tmpstr=tmpbuf1;
                        joiner=CheckJoiners(tmpnick,channel,from_server,NULL);
                        if (joiner) {
                            while (1) {
                                tmpcommand=new_next_arg(tmpstr,&tmpstr);
                                if (!tmpcommand) break;
                                *tmpbuf2='\0';
                                if (!my_stricmp("$M",tmpcommand)) {
                                    do {
                                        tmpstr1=new_next_arg(tmpstr,&tmpstr);
                                        if (!tmpstr1) break;
                                        if (*tmpstr1=='$' && *(tmpstr1+1)=='0') {
                                            tmpstr1++;
                                            tmpstr1++;
                                            if (!joiner) strmcat(tmpbuf2,tmpnick,sizeof(tmpbuf2) - 1);
                                            else strmcat(tmpbuf2,joiner->nick,sizeof(tmpbuf2) - 1);
                                            strmcat(tmpbuf2,tmpstr1,sizeof(tmpbuf2) - 1);
                                        }
                                        else if (!my_stricmp("$C",tmpstr1))
                                            strmcat(tmpbuf2,channel,sizeof(tmpbuf2) - 1);
                                        else if (*tmpstr1=='$' && *(tmpstr1+1)=='N') {
                                            tmpstr1++;
                                            tmpstr1++;
                                            strmcat(tmpbuf2,get_server_nickname(from_server),sizeof(tmpbuf2) - 1);
                                            strmcat(tmpbuf2,tmpstr1,sizeof(tmpbuf2) - 1);
                                        }
                                        else if (*tmpstr1!=';') strmcat(tmpbuf2,tmpstr1,sizeof(tmpbuf2) - 1);
                                        strmcat(tmpbuf2," ",sizeof(tmpbuf2) - 1);
                                    } while (tmpstr1 && *tmpstr1!=';');
                                    if (!kicked) me(NULL,tmpbuf2,NULL);
                                    else {
                                        snprintf(tmpbuf3,sizeof(tmpbuf3),"-CMD ME %s",tmpbuf2);
                                        waitcmd(NULL,tmpbuf3,NULL);
                                    }
                                }
                                if (!my_stricmp("$S",tmpcommand)) {
                                    do {
                                        tmpstr1=new_next_arg(tmpstr,&tmpstr);
                                        if (!tmpstr1) break;
                                        if (*tmpstr1=='$' && *(tmpstr1+1)=='0') {
                                            tmpstr1++;
                                            tmpstr1++;
                                            if (!joiner) strmcat(tmpbuf2,tmpnick,sizeof(tmpbuf2) - 1);
                                            else strmcat(tmpbuf2,joiner->nick,sizeof(tmpbuf2) - 1);
                                            strmcat(tmpbuf2,tmpstr1,sizeof(tmpbuf2) - 1);
                                        }
                                        else if (!my_stricmp("$C",tmpstr1))
                                            strmcat(tmpbuf2,channel,sizeof(tmpbuf2) - 1);
                                        else if (*tmpstr1=='$' && *(tmpstr1+1)=='N') {
                                            tmpstr1++;
                                            tmpstr1++;
                                            strmcat(tmpbuf2,get_server_nickname(from_server),sizeof(tmpbuf2) - 1);
                                            strmcat(tmpbuf2,tmpstr1,sizeof(tmpbuf2) - 1);
                                        }
                                        else if (*tmpstr1!=';') strmcat(tmpbuf2,tmpstr1,sizeof(tmpbuf2) - 1);
                                        strmcat(tmpbuf2," ",sizeof(tmpbuf2) - 1);
                                    } while (tmpstr1 && *tmpstr1!=';');
                                    if (!kicked) send_text(channel,tmpbuf2,"PRIVMSG");
                                    else {
                                        snprintf(tmpbuf3,sizeof(tmpbuf3),"-CMD MSG %s %s",channel,tmpbuf2);
                                        waitcmd(NULL,tmpbuf3,NULL);
                                    }
                                }
                                if (!my_stricmp("$K",tmpcommand)) {
                                    do {
                                        tmpstr1=new_next_arg(tmpstr,&tmpstr);
                                        if (!tmpstr1) break;
                                        if (*tmpstr1=='$' && *(tmpstr1+1)=='0') {
                                            tmpstr1++;
                                            tmpstr1++;
                                            if (!joiner) strmcat(tmpbuf2,tmpnick,sizeof(tmpbuf2) - 1);
                                            else strmcat(tmpbuf2,joiner->nick,sizeof(tmpbuf2) - 1);
                                            strmcat(tmpbuf2,tmpstr1,sizeof(tmpbuf2) - 1);
                                        }
                                        else if (!my_stricmp("$C",tmpstr1))
                                            strmcat(tmpbuf2,channel,sizeof(tmpbuf2) - 1);
                                        else if (*tmpstr1=='$' && *(tmpstr1+1)=='N') {
                                            tmpstr1++;
                                            tmpstr1++;
                                            strmcat(tmpbuf2,get_server_nickname(from_server),sizeof(tmpbuf2) - 1);
                                            strmcat(tmpbuf2,tmpstr1,sizeof(tmpbuf2) - 1);
                                        }
                                        else if (*tmpstr1!=';') strmcat(tmpbuf2,tmpstr1,sizeof(tmpbuf2) - 1);
                                        strmcat(tmpbuf2," ",sizeof(tmpbuf2) - 1);
                                    } while (tmpstr1 && *tmpstr1!=';');
                                    while (*tmpbuf2 && tmpbuf2[strlen(tmpbuf2)-1]==' ') tmpbuf2[strlen(tmpbuf2)-1]=0;
                                    if (tmpbuf2[0]) comment=tmpbuf2;
                                    else comment=DefaultSK;
#ifdef CELE
                                    send_to_server("KICK %s %s :%s %s",channel,
                                                   joiner->nick,comment,CelerityL);
#else  /* CELE */
                                    send_to_server("KICK %s %s :%s",channel,
                                                   joiner->nick,comment);
#endif /* CELE */
                                    kicked=1;
                                }
                            }
                        }
                        else say("Can't find %s on %s",tmpnick,channel);
                    }
                    else {
                        snprintf(tmpbuf1,sizeof(tmpbuf1),"SK # nick (# is from 1 to %d)",NumberOfScatterKicks);
                        PrintUsage(tmpbuf1);
                    }
                }
                else NotChanOp(channel);
            }
            else {
                snprintf(tmpbuf1,sizeof(tmpbuf1),"SK # nick (# is from 1 to %d)",NumberOfScatterKicks);
                PrintUsage(tmpbuf1);
            }
        }
        else say("No scatter kicks defined");
    }
    else NoWindowChannel();
}

/* Randomly picks a funny message and kicks nick */
void RandomScatterKick(char *command, char *args, char *subargs)
{
    int  number=0;
    char *channel;
    char *tmpnick=(char *) 0;
    char tmpbuf[mybufsize/16];

    channel=get_channel_by_refnum(0);
    if (channel) {
        if (NumberOfScatterKicks) {
            tmpnick=new_next_arg(args,&args);
            if (tmpnick) {
                srand(time(0));
                number=rand()%NumberOfScatterKicks+1;
                snprintf(tmpbuf,sizeof(tmpbuf),"%d %s",number,tmpnick);
                ScatterKick(NULL,tmpbuf,NULL);
            }
            else PrintUsage("RANSK nick");
        }
        else say("No scatter kicks defined");
    }
    else NoWindowChannel();
}
#endif

#ifdef EXTRAS
/* Kicks nick with last notice */
void LastNoticeKick(char *command, char *args, char *subargs)
{
    char *channel;
    char *tmpnick;
    char *notice=server_list[from_server].LastNotice;
    NickList *joiner;
    ChannelList *chan;

    if (!(*args)) PrintUsage("DIRLNK nick");
    else {
        channel=get_channel_by_refnum(0);
        if (channel) {
            chan=lookup_channel(channel,curr_scr_win->server,0);
            if (chan && HAS_OPS(chan->status)) {
                tmpnick=new_next_arg(args,&args);
                joiner=CheckJoiners(tmpnick,channel,curr_scr_win->server,chan);
                if (joiner) {
#ifdef CELE
                    if (notice) send_to_server("KICK %s %s :%s %s",
                                               channel,tmpnick,notice,CelerityL);
                    else send_to_server("KICK %s %s :%s %s",
                                        channel,tmpnick,DefaultK,CelerityL);
#else  /* CELE */
                    if (notice) send_to_server("KICK %s %s :%s",channel,tmpnick,notice);
                    else send_to_server("KICK %s %s :%s",channel,tmpnick,DefaultK);
#endif /* CELE */
                }
                else say("Can't find %s on %s.",tmpnick,channel);
            }
            else NotChanOp(channel);
        }
        else NoWindowChannel();
    }
}
#endif

/* Prints some statistics about nick */
void NickStat(char *command, char *args, char *subargs)
{
    int  found = 0;
    char *tmpnick;
#ifdef WANTANSI
    char nsnbuf[mybufsize / 4];
    char nscbuf[mybufsize / 4];
#endif
    NickList *joiner;
    ChannelList *chan;

    if ((tmpnick = new_next_arg(args, &args))) {
        for (chan = server_list[curr_scr_win->server].chan_list; chan; chan = chan->next) {
            for (joiner = chan->nicks; joiner; joiner = joiner->next) {
                if (wild_match(tmpnick, joiner->nick)) {
                    if (!found) {
                        say("Nick      Channel             +o    -o    +h    -h    +b    -b  kick  nick  pub");
                        found = 1;
                    }
#ifdef WANTANSI
                    colorize_and_pad(joiner->nick, 9, nsnbuf, sizeof(nsnbuf), 1, 1);
                    colorize_and_pad(chan->channel, 17, nscbuf, sizeof(nscbuf), 0, 1);
                    say("%s %s %4d  %4d  %4d  %4d  %4d  %4d  %4d  %4d %4d",
                        nsnbuf, nscbuf,
#else
                    say("%-9.9s %-17.17s %4d  %4d  %4d  %4d  %4d  %4d  %4d  %4d %4d",
                        joiner->nick, chan->channel,
#endif
                        joiner->pluso, joiner->minuso,
                        joiner->plush, joiner->minush,
                        joiner->plusb, joiner->minusb,
                        joiner->kick, joiner->nickc, joiner->publics);
                }
            }
        }
        if (!found) say("No nicks matched %s", tmpnick);
    }
    else PrintUsage("NWHOIS filter");
}

/* Adds nick to notify list */
void AddNotify(char *command, char *args, char *subargs)
{
    char *tmpnick;

    if (*args) {
        while ((tmpnick=new_next_arg(args,&args)))
            notify(NULL,tmpnick,NULL);
    }
    else PrintUsage("ADDN nick [nick ...]");
}

/* Removes nick from notify list */
void RemoveNotify(char *command, char *args, char *subargs)
{
    char *tmpnick;
    char *tmpbuf = NULL;

    if (*args) {
        while ((tmpnick = new_next_arg(args, &args))) {
            malloc_strcat(&tmpbuf, " -");
            malloc_strcat(&tmpbuf, tmpnick);
        }
        if (tmpbuf) {
            notify(NULL, tmpbuf, NULL);
            new_free(&tmpbuf);
            return;
        }
    }
    PrintUsage("REMN nick [nick ...]");
}

/* Handles notify reply */
void HandleNotifyOn(char *nick, int server)
{
    AddDelayNotify(nick);
}

/* Handles userhost reply */
void HandleUserhost(WhoisStuff *wistuff, char *tmpnick)
{
    char tmpbuf1[mybufsize/4];
#ifdef WANTANSI
    char tmpbuf2[mybufsize/4];
    char nbuf[COLORIZED_NICK_LEN];
#endif
    NotifyList *notify;
#ifdef WANTANSI
    char   *colnick;
#else
    time_t timenow;

    timenow=time((time_t *) 0);
#endif
    inSZNotify--;
    if (inSZNotify==1) inSZNotify=0;
    if (!wistuff->nick) return;
    notify_mark(wistuff->nick,2+wistuff->not_on,0);
    if (wistuff->not_on) return;
    snprintf(tmpbuf1,sizeof(tmpbuf1),"%s@%s",wistuff->user,wistuff->host);
#if defined(EXTRAS) || defined(FLIER)
    CheckInvite(wistuff->nick,tmpbuf1,parsing_server_index);
#endif
    notify=(NotifyList *) list_lookup((List **) &notify_list,wistuff->nick,
                                      !USE_WILDCARDS,!REMOVE_FROM_LIST);
    if (notify) {
        malloc_strcpy(&(notify->nick),wistuff->nick);
        malloc_strcpy(&(notify->userhost),tmpbuf1);
        if (notify->mask) {
            char tmpbuf3[mybufsize/4];
            char tmpbuf4[mybufsize/4];

            snprintf(tmpbuf3,sizeof(tmpbuf3),"%s!%s",notify->nick,notify->mask);
            snprintf(tmpbuf4,sizeof(tmpbuf4),"%s!%s",notify->nick,notify->userhost);
            if (!wild_match(tmpbuf3,tmpbuf4)) return;
        }
    }
#ifndef LITE
    if (do_hook(NOTIFY_SIGNON_UH_LIST,"%s %s %s",wistuff->nick,wistuff->user,wistuff->host))
#endif
    {
#ifdef WANTANSI
        snprintf(tmpbuf2,sizeof(tmpbuf2),"%s!%s",wistuff->nick,tmpbuf1);
        if (CheckUsers(tmpbuf2,NULL)) {
            notify->isfriend=1;
            colnick=CmdsColors[COLNOTIFY].color6;
        }
        else colnick=CmdsColors[COLNOTIFY].color1;
        ColorUserHost(tmpbuf1,CmdsColors[COLNOTIFY].color2,tmpbuf2,1);
#ifdef CELECOSM
        snprintf(tmpbuf1,sizeof(tmpbuf1),"[sign%son%s]  %s%s%s %s ",
                CmdsColors[COLNOTIFY].color4,Colors[COLOFF],
                colnick,colorize_nick(wistuff->nick, nbuf, sizeof(nbuf)),Colors[COLOFF],tmpbuf2);
        if (Stamp<2) put_it("%s %s<%s%s%s>",CelerityNtfy,tmpbuf1,
                            CmdsColors[COLNOTIFY].color3,update_clock(0,0,GET_TIME),Colors[COLOFF]);
        else say("%s",tmpbuf1);
#else  /* CELECOSM */
        snprintf(tmpbuf1,sizeof(tmpbuf1),"Sign%sOn%s detected: %s%s%s %s ",
                CmdsColors[COLNOTIFY].color4,Colors[COLOFF],
                colnick,colorize_nick(wistuff->nick, nbuf, sizeof(nbuf)),Colors[COLOFF],tmpbuf2);
        if (Stamp<2) put_it("%s %s[%s%s%s]",CelerityNtfy,tmpbuf1,
                            CmdsColors[COLNOTIFY].color3,update_clock(0,0,GET_TIME),Colors[COLOFF]);
        else say("%s",tmpbuf1);
#endif /* CELECOSM */
#else  /* WANTANSI */
        if (Stamp<2) put_it("%s SignOn detected: %s (%s) [%s]",CelerityNtfy,
                            wistuff->nick,tmpbuf1,update_clock(0,0,GET_TIME));
        else say("SignOn detected: %s (%s)",wistuff->nick,tmpbuf1);
#endif /* WANTANSI */
    }
    snprintf(tmpbuf1,sizeof(tmpbuf1),"Signon by %s (%s@%s) detected",wistuff->nick,wistuff->user,
            wistuff->host);
    AwaySave(tmpbuf1,SAVENOTIFY);
}

/* Handles notify off reply */
void HandleNotifyOff(char *nick, time_t timenow)
{
    char tmpbuf1[mybufsize/4];

#ifdef WANTANSI
    char nbuf[COLORIZED_NICK_LEN];
#ifdef CELECOSM
    if (Stamp<2) put_it("%s [sign%soff%s]  %s%s%s <%s%s%s>",CelerityNtfy,
                        CmdsColors[COLNOTIFY].color4,Colors[COLOFF],
                        CmdsColors[COLNOTIFY].color1,colorize_nick(nick, nbuf, sizeof(nbuf)),Colors[COLOFF],
                        CmdsColors[COLNOTIFY].color3,update_clock(0,0,GET_TIME),Colors[COLOFF]);
    else say("[sign%soff%s]  %s%s%s",
             CmdsColors[COLNOTIFY].color4,Colors[COLOFF],
             CmdsColors[COLNOTIFY].color1,colorize_nick(nick, nbuf, sizeof(nbuf)),Colors[COLOFF]);
#else  /* CELECOSM */
    if (Stamp<2) put_it("%s Sign%sOff%s detected: %s%s%s [%s%s%s]",CelerityNtfy,
                        CmdsColors[COLNOTIFY].color4,Colors[COLOFF],
                        CmdsColors[COLNOTIFY].color1,colorize_nick(nick, nbuf, sizeof(nbuf)),Colors[COLOFF],
                        CmdsColors[COLNOTIFY].color3,update_clock(0,0,GET_TIME),Colors[COLOFF]);
    else say("Sign%sOff%s detected: %s%s%s",
             CmdsColors[COLNOTIFY].color4,Colors[COLOFF],
             CmdsColors[COLNOTIFY].color1,colorize_nick(nick, nbuf, sizeof(nbuf)),Colors[COLOFF]);
#endif /* CELECOSM */
#else  /* WANTANSI */
    if (Stamp<2) put_it("%s SignOff detected: %s [%s]",CelerityNtfy,nick,update_clock(0,0,GET_TIME));
    else say("SignOff detected: %s",nick);
#endif /* WANTANSI */
    snprintf(tmpbuf1,sizeof(tmpbuf1),"Signoff by %s detected",nick);
    AwaySave(tmpbuf1,SAVENOTIFY);
}

/* Handles notify userhost off reply */
void HandleNotifyOffUh(char *nick, char *userhost, char *mask, time_t timenow, int isfriend)
{
    char tmpbuf1[mybufsize/4];
#ifdef WANTANSI
    char *colnick;
    char tmpbuf2[mybufsize/4];
    char nbuf[COLORIZED_NICK_LEN];
#endif

    if (mask) {
        char tmpbuf3[mybufsize/4];

        snprintf(tmpbuf1,sizeof(tmpbuf1),"%s!%s",nick,mask);
        snprintf(tmpbuf3,sizeof(tmpbuf3),"%s!%s",nick,userhost);
        if (!wild_match(tmpbuf1,tmpbuf3)) return;
    }
#ifdef WANTANSI
    if (isfriend) colnick=CmdsColors[COLNOTIFY].color6;
    else colnick=CmdsColors[COLNOTIFY].color1;
    ColorUserHost(userhost,CmdsColors[COLNOTIFY].color2,tmpbuf2,1);
#ifdef CELECOSM
    snprintf(tmpbuf1,sizeof(tmpbuf1),"[sign%soff%s]  %s%s%s %s",
            CmdsColors[COLNOTIFY].color4,Colors[COLOFF],
            colnick,colorize_nick(nick, nbuf, sizeof(nbuf)),Colors[COLOFF],tmpbuf2);
    if (Stamp<2) put_it("%s %s <%s%s%s>",CelerityNtfy,tmpbuf1,
                        CmdsColors[COLNOTIFY].color3,update_clock(0,0,GET_TIME),Colors[COLOFF]);
    else say("%s",tmpbuf1);
#else  /* CELECOSM */
    snprintf(tmpbuf1,sizeof(tmpbuf1),"Sign%sOff%s detected: %s%s%s %s",
            CmdsColors[COLNOTIFY].color4,Colors[COLOFF],
            colnick,colorize_nick(nick, nbuf, sizeof(nbuf)),Colors[COLOFF],tmpbuf2);
    if (Stamp<2) put_it("%s %s [%s%s%s]",CelerityNtfy,tmpbuf1,
                        CmdsColors[COLNOTIFY].color3,update_clock(0,0,GET_TIME),Colors[COLOFF]);
    else say("%s",tmpbuf1);
#endif /* CELECOSM */
#else  /* WANTANSI */
    if (Stamp<2) put_it("%s SignOff detected: %s (%s) [%s]",CelerityNtfy,
                        nick,userhost,update_clock(0,0,GET_TIME));
    else say("SignOff detected: %s (%s)",nick,userhost);
#endif /* WANTANSI */
    snprintf(tmpbuf1,sizeof(tmpbuf1),"Signoff by %s (%s) detected",nick,userhost);
    AwaySave(tmpbuf1,SAVENOTIFY);
}

/* Lists all users on notify list */
void ListNotify(char *command, char *args, char *subargs)
{
    int  i;
    int  count;
    int  maskmatch;
    int  doonline = 1;
    int  dooffline = 1;
    char *opt;
#ifdef WANTANSI
    char *ncolor;
#endif
    char *list = (char *) 0;
    char *msg;
    char tmpbuf1[mybufsize / 4];
#ifdef WANTANSI
    char tmpbuf2[mybufsize / 4];
    char ntfnbuf[COLORIZED_NICK_LEN + 14];
#endif
    NotifyList *notify, *tmp;

    if (*args) {
        while ((opt = new_next_arg(args, &args))) {
            if (!my_stricmp(opt, "-O")) dooffline = 0;
            else if (!my_stricmp(opt, "-N")) doonline = 0;
            else {
                PrintUsage("LISTN [-O|-N]");
                return;
            }
        }
    }
    if (!doonline && !dooffline) {
        say("Nothing to display on notify list (both -O and -N specified)");
        return;
    }
    say("Listing all the people on your notify list");
    for (tmp = notify_list; tmp; tmp = tmp->next)
        tmp->printed = 0;
    for (i = 0; i < 2; i++) {
        if (i == 0 && !doonline)
            continue;
        else if (i == 1 && !dooffline)
            continue;
        if (i == 0) {
#ifdef CELECOSM
            msg = "/present/";
#else
            msg = "(Present)";
#endif /* CELECOSM */
        }
        else {
#ifdef CELECOSM
            msg = "/missing/";
#else
            msg = "(Absent)";
#endif /* CELECOSM */
        }
        for (notify = notify_list; notify; notify = notify->next) {
            /* skip users not online */
            if ((i == 0) && (notify->flag != 1)) continue;
            /* skip online users */
            if ((i == 1) && (notify->flag == 1)) continue;
            /* skip already printed entries */
            if (notify->printed) continue;
            /* if a group is found print all entries in that group */
            if (notify->group) {
                if (NotifyMode == 2)
                    say("%s [%s]", msg, notify->group);
                for (tmp = notify; tmp; tmp = tmp->next) {
                    /* skip entry if group doesn't match */
                    if (!tmp->group || strcmp(notify->group, tmp->group)) continue;
                    /* skip users not online */
                    if ((i == 0) && (tmp->flag != 1)) continue;
                    /* skip online users */
                    if ((i == 1) && (tmp->flag == 1)) continue;
                    tmp->printed = 1;
#ifdef WANTANSI
                    if (i == 0)
                        ncolor = tmp->isfriend ? CmdsColors[COLNOTIFY].color6 : CmdsColors[COLNOTIFY].color5;
                    else
                        ncolor = CmdsColors[COLNOTIFY].color1;
#endif /* WANTANSI */
                    /* if notify is verbose print entry immediately */
                    if (NotifyMode == 2) {
                        if (i == 0) msg = "         ";
                        else msg = "        ";
                        maskmatch = 1;
                        if (notify->mask) {
                            char tmpbuf3[mybufsize / 4];

                            snprintf(tmpbuf1, sizeof(tmpbuf1), "%s!%s", tmp->nick, tmp->mask);
                            snprintf(tmpbuf3, sizeof(tmpbuf3), "%s!%s", tmp->nick, tmp->userhost);
                            if (!wild_match(tmpbuf1, tmpbuf3)) maskmatch = 0;
                        }
#ifdef WANTANSI
                        colorize_and_pad(tmp->nick, 13, ntfnbuf, sizeof(ntfnbuf), 1, 0);
                        if (tmp->userhost && maskmatch) {
                            ColorUserHost(tmp->userhost, CmdsColors[COLNOTIFY].color2, tmpbuf2, 1);
                            say("%s %s%s%s %s", msg, ncolor, ntfnbuf, Colors[COLOFF], tmpbuf2);
                        }
                        else say("%s %s%s%s", msg, ncolor, ntfnbuf, Colors[COLOFF]);
#else
                        if (tmp->userhost && maskmatch)
                            say("%s %c%-13s%c [%s]", msg, bold, tmp->nick, bold, notify->userhost);
                        else say("%s %c%-13s%c", msg, bold, tmp->nick, bold);
#endif /* WANTANSI */
                    }
                    else {
#ifdef WANTANSI
                        snprintf(tmpbuf1, sizeof(tmpbuf1), " %s%s%s", ncolor, tmp->nick, Colors[COLOFF]);
#else
                        snprintf(tmpbuf1, sizeof(tmpbuf1), " %s", tmp->nick);
#endif /* WANTANSI */
                        malloc_strcat(&list, tmpbuf1);
                    }
                }
                if (list) {
                    say("%s [%s]%s", msg, notify->group, list);
                    new_free(&list);
                    if (i == 0) msg = "         ";
                    else msg = "        ";
                }
            }
        }
        count = 0;
        /* print the rest of list */
        for (notify = notify_list; notify; notify = notify->next) {
            /* skip users not online */
            if ((i == 0) && (notify->flag != 1)) continue;
            /* skip online users */
            if ((i == 1) && (notify->flag == 1)) continue;
            /* skip already printed entries */
            if (notify->printed) continue;
            if (count == 0) {
                if (NotifyMode == 2) {
                    say("%s [no group]", msg);
                    if (i == 0) msg = "         ";
                    else msg = "        ";
                }
            }
            count++;
            notify->printed = 1;
#ifdef WANTANSI
            if (i == 0)
                ncolor = notify->isfriend ? CmdsColors[COLNOTIFY].color6 : CmdsColors[COLNOTIFY].color5;
            else
                ncolor = CmdsColors[COLNOTIFY].color1;
#endif /* WANTANSI */
            /* if notify is verbose print entry immediately */
            if (NotifyMode == 2) {
                maskmatch = 1;
                if (notify->mask) {
                    char tmpbuf3[mybufsize / 4];

                    snprintf(tmpbuf1, sizeof(tmpbuf1), "%s!%s", notify->nick, notify->mask);
                    snprintf(tmpbuf3, sizeof(tmpbuf3), "%s!%s", notify->nick, notify->userhost);
                    if (!wild_match(tmpbuf1, tmpbuf3)) maskmatch = 0;
                }
#ifdef WANTANSI
                colorize_and_pad(notify->nick, 13, ntfnbuf, sizeof(ntfnbuf), 1, 0);
                if (notify->userhost && maskmatch) {
                    ColorUserHost(notify->userhost, CmdsColors[COLNOTIFY].color2, tmpbuf2, 1);
                    say("%s %s%s%s %s", msg, ncolor, ntfnbuf, Colors[COLOFF], tmpbuf2);
                }
                else say("%s %s%s%s", msg, ncolor, ntfnbuf, Colors[COLOFF]);
#else
                if (notify->userhost && maskmatch)
                    say("%s %c%-13s%c [%s]", msg, bold, notify->nick, bold, notify->userhost);
                else say("%s %c%-13s%c", msg, bold, notify->nick, bold);
#endif /* WANTANSI */
                if (i == 0) msg = "         ";
                else msg = "        ";
            }
            else {
#ifdef WANTANSI
                snprintf(tmpbuf1, sizeof(tmpbuf1), " %s%s%s", ncolor, notify->nick, Colors[COLOFF]);
#else
                snprintf(tmpbuf1, sizeof(tmpbuf1), " %s", tmp->nick);
#endif /* WANTANSI */
                malloc_strcat(&list, tmpbuf1);
            }
        }
        if (list) {
            say("%s%s", msg, list);
            new_free(&list);
        }
    }
}

/* Clears bans in ChannelList */
/* Also clears hash table */
void ClearBans(ChannelList *chan)
{
    int i;
    struct bans *tmpban;
    struct bans *tmpbant;
    struct hashstr *tmp;

    InvalidateBanPager(chan);
    for (tmpbant=chan->banlist;tmpbant;) {
        tmpban=tmpbant;
        tmpbant=tmpbant->next;
        new_free(&(tmpban->ban));
        new_free(&(tmpban->who));
        new_free(&tmpban);
    }
    chan->banlist=(struct bans *) 0;
    for (i=0;i<HASHTABLESIZE;i++) {
        for (;chan->nickshash[i];) {
            tmp=chan->nickshash[i];
            chan->nickshash[i]=chan->nickshash[i]->next;
            new_free(&tmp);
        }
        chan->nickshash[i]=(struct hashstr *) 0;
    }
}

/* Handles all things when you get ops */
void HandleGotOps(char *mynick, ChannelList *chan)
{
    int  done;
    int  count = 0;
    int  opped;
    int  countv = 0;
    int  max = get_int_var(MAX_MODES_VAR);
    char *tmpmode = NULL;
    char *tmpmodev = NULL;
    char *reason;
    char tmpbuf[mybufsize / 4];
    char modebuf[mybufsize / 8];
    char modebufv[mybufsize / 8];
    NickList *tmp;
    WhowasList *ww;
    struct bans *tmpban;

    if (chan && (chan->FriendList || chan->BKList)) {
        count = 0;
        memset(modebuf, 0, sizeof(modebuf));
        memset(modebufv, 0, sizeof(modebufv));
        if (chan->FriendList) {
            for (tmpban = chan->banlist; tmpban; tmpban = tmpban->next) {
                if (tmpban->exception) continue;
                for (tmp = chan->nicks; tmp; tmp = tmp->next) {
                    if (tmp->frlist && ((tmp->frlist->privs) & (FLPROT | FLGOD)) &&
                            ((tmp->frlist->privs) & FLUNBAN)) {
                        snprintf(tmpbuf, sizeof(tmpbuf), "%s!%s",
                                 tmp->nick, tmp->userhost);
                        if (wild_match(tmpban->ban, tmpbuf)) {
                            count++;
                            strmcat(modebuf, "-b", sizeof(modebuf) - 1);
                            snprintf(tmpbuf, sizeof(tmpbuf), " %s", tmpban->ban);
                            malloc_strcat(&tmpmode, tmpbuf);
                            break;
                        }
                    }
                }
                if (!tmp) {
                    for (ww = whowas_userlist_list; ww; ww = ww->next) {
                        if (ww->nicklist->frlist &&
                            ((ww->nicklist->frlist->privs) & (FLPROT | FLGOD))
                                && ((ww->nicklist->frlist->privs) & FLUNBAN)) {
                            if (ww->nicklist->userhost)
                                snprintf(tmpbuf, sizeof(tmpbuf), "%s!%s",
                                         ww->nicklist->nick, ww->nicklist->userhost);
                            else strmcpy(tmpbuf, ww->nicklist->nick, sizeof(tmpbuf));
                            if (wild_match(tmpban->ban, tmpbuf)) {
                                count++;
                                strmcat(modebuf, "-b", sizeof(modebuf) - 1);
                                snprintf(tmpbuf, sizeof(tmpbuf), " %s", tmpban->ban);
                                malloc_strcat(&tmpmode, tmpbuf);
                            }
                            break;
                        }
                    }
                }
                if (count == max) {
                    count = 0;
                    send_to_server("MODE %s %s %s", chan->channel, modebuf, tmpmode);
                    new_free(&tmpmode);
                    memset(modebuf, 0, sizeof(modebuf));
                }
            }
            if (count) {
                count = 0;
                send_to_server("MODE %s %s %s", chan->channel, modebuf, tmpmode);
                new_free(&tmpmode);
                memset(modebuf, 0, sizeof(modebuf));
            }
            for (tmp = chan->nicks; tmp; tmp = tmp->next) {
                opped = 0;
                if (!(tmp->chanop)) {
                    if (tmp->frlist &&
                        ((tmp->frlist->privs) & FLOP) && !(tmp->frlist->passwd) &&
                        (((tmp->frlist->privs) & FLAUTOOP) || 
                        ((tmp->frlist->privs) & FLINSTANT)))
                    {
                        count++;
                        opped = 1;
                        strmcat(modebuf, "+o", sizeof(modebuf) - 1);
                        snprintf(tmpbuf, sizeof(tmpbuf), " %s", tmp->nick);
                        malloc_strcat(&tmpmode, tmpbuf);
                        if (count == max) {
                            count = 0;
                            send_to_server("MODE %s %s %s", chan->channel,
                                    modebuf, tmpmode);
                            new_free(&tmpmode);
                            memset(modebuf, 0, sizeof(modebuf));
                        }
                    }
                }
                if (!opped && !(tmp->chanop) && !(tmp->hasvoice)) {
                    if (tmp->frlist && ((tmp->frlist->privs) & FLVOICE) &&
                        (((tmp->frlist->privs) & FLAUTOOP) ||
                        ((tmp->frlist->privs) & FLINSTANT)))
                    {
                        countv++;
                        strmcat(modebufv, "+v", sizeof(modebufv) - 1);
                        snprintf(tmpbuf, sizeof(tmpbuf), " %s", tmp->nick);
                        malloc_strcat(&tmpmodev, tmpbuf);
                        if (countv == max) {
                            countv = 0;
                            send_to_server("MODE %s %s %s", chan->channel,
                                           modebufv, tmpmodev);
                            new_free(&tmpmodev);
                            memset(modebufv, 0, sizeof(modebufv));
                        }
                    }
                }
            }
            if (count) {
                send_to_server("MODE %s %s %s", chan->channel, modebuf, tmpmode);
                new_free(&tmpmode);
            }
            if (countv) {
                send_to_server("MODE %s %s %s", chan->channel, modebufv, tmpmodev);
                new_free(&tmpmodev);
            }
        }
        if (chan->BKList) {
            memset(modebuf, 0, sizeof(modebuf));
            count = 0;
            for (tmp = chan->nicks; tmp; tmp = tmp->next) {
                done = 0;
                if (chan->Bitch && my_stricmp(tmp->nick, mynick) && tmp->chanop
                    && (!tmp->frlist ||
                        (tmp->frlist &&
                         !((tmp->frlist->privs) & (FLOP | FLAUTOOP | FLINSTANT))))) {
                    strmcat(modebuf, "-o", sizeof(modebuf) - 1);
                    snprintf(tmpbuf, sizeof(tmpbuf), " %s", tmp->nick);
                    malloc_strcat(&tmpmode, tmpbuf);
                    count++;
                    done = 1;
                }
                if (tmp->shitlist && tmp->shitlist->shit) {
                    reason = NULL;
                    if ((tmp->shitlist->shit) & SLDEOP) {
                        if (!done && tmp->chanop) {
                            strmcat(modebuf, "-o", sizeof(modebuf) - 1);
                            snprintf(tmpbuf, sizeof(tmpbuf), " %s", tmp->nick);
                            malloc_strcat(&tmpmode, tmpbuf);
                            count++;
                        }
                    }
                    if ((tmp->shitlist->shit) & SLKICK) {
                        if (tmp->shitlist->reason[0]) reason = tmp->shitlist->reason;
                        else reason = DefaultABK;
#ifdef CELE
                        send_to_server("KICK %s %s :%s %s", chan->channel,
                                       tmp->nick,reason, CelerityL);
#else  /* CELE */
                        send_to_server("KICK %s %s :%s", chan->channel,
                                       tmp->nick, reason);
#endif /* CELE */
                    }
                    if ((tmp->shitlist->shit) & SLBAN)
                        send_to_server("MODE %s -o+b %s %s", chan->channel,
                                       tmp->nick, tmp->shitlist->userhost);

                    if ((tmp->shitlist->shit) & SLIGNORE) {
                        snprintf(tmpbuf, sizeof(tmpbuf), "%s ALL", tmp->userhost);
                        Ignore(NULL, tmpbuf, tmpbuf);
                        break;
                    }
                }
                if (count == max) {
                    send_to_server("MODE %s %s %s", chan->channel, modebuf,
                                   tmpmode);
                    new_free(&tmpmode);
                    count = 0;
                    memset(modebuf, 0, sizeof(modebuf));
                }
            }
            if (count) {
                send_to_server("MODE %s %s %s", chan->channel, modebuf, tmpmode);
                new_free(&tmpmode);
            }
            CheckPermBans(chan);
        }
    }
    if (chan) {
#ifdef EXTRAS
        CheckLock(chan->channel, from_server, chan);
        CheckTopic(chan->channel, from_server, chan);
#endif
        /* request topic when we get opped on anonymous channel
           to show correct topic info on hybrid7 ircd */
        if (chan && ((chan->mode) & MODE_ANONYMOUS) &&
            (get_server_version(from_server) == Server2_12)) {
            send_to_server("TOPIC %s", chan->channel);
        }
        if (chan->repeatexceptions) {
            chan->repeatexceptions = 0;
            if (server_list[from_server].SZUnban < 2)
                server_list[from_server].SZUnban = 2;
            else server_list[from_server].SZUnban++;
            send_to_server("MODE %s e", chan->channel);
        }
    }
}

/* This executes when you quit from IRC */
void MyQuit(char *reason)
{
    int active=0;
    DCC_list *client;

    for (client=ClientList;client;client=client->next)
        active|=(client->flags)&DCC_ACTIVE;
    if (active) {
        if (get_int_var(BEEP_VAR)) term_beep();
#ifdef WANTANSI
        say("You have DCCs %sactive%s",CmdsColors[COLWARNING].color1,Colors[COLOFF]);
#else
        say("You have DCCs %cactive%c",bold,bold);
#endif
        Cdcc(NULL,NULL,NULL);
        add_wait_prompt("Press any key to continue, 'q' to quit from IRC",MyQuitPrompt,reason,WAIT_PROMPT_KEY);
    }
    else MyQuitPrompt(reason,"q");
}

/* Prompt when you quit if you have dccs pending */
void MyQuitPrompt(char *reason, char *line)
{
    int max;
    int i;
    char *tmpstr=NULL;
    char *mynick;
#ifdef WANTANSI
    char *colnick;
    NickList *joiner;
#endif
    char tmpbuf1[mybufsize/4+1];
    char tmpbuf2[mybufsize/4+1];

    if (reason) tmpstr=reason;
#ifdef CELE
    else tmpstr=CeleSignoff();
#else
    else if (NumberOfSignOffMsgs) tmpstr=PickSignOff();
#endif
    if (!tmpstr) {
        if (DefaultSignOff && *DefaultSignOff) tmpstr=DefaultSignOff;
        else tmpstr=(char *) "Leaving";
    }
    strmcpy(tmpbuf2,tmpstr,mybufsize/4);
    if (line && (*line=='q' || *line=='Q')) {
        max=number_of_servers;
        for (i=0;i<max;i++)
            if (is_server_connected(i)) {
                from_server=i;
                strmcpy(tmpbuf1,tmpbuf2,mybufsize/4+1);
                send_to_server("QUIT :%s",tmpbuf1);
                strmcpy(tmpbuf1,tmpbuf2,mybufsize/4+1);
                mynick=get_server_nickname(from_server);
#ifdef WANTANSI
                joiner=CheckJoiners(mynick,NULL,from_server,NULL);
                if (joiner && joiner->shitlist && joiner->shitlist->shit)
                    colnick=CmdsColors[COLLEAVE].color5;
                else if (joiner && joiner->frlist && joiner->frlist->privs)
                    colnick=CmdsColors[COLLEAVE].color4;
                else colnick=CmdsColors[COLLEAVE].color1;
                say("Signoff: %s%s%s (%s%s%s)",
                    colnick,mynick,Colors[COLOFF],
                    CmdsColors[COLLEAVE].color3,tmpbuf1,Colors[COLOFF]);
#else
                say("Signoff: %s (%s)",mynick,tmpbuf1);
#endif
            }
        irc_exit(IRCQuit);
    }
}

/* Adds nick to delay op list */
void AddDelayOp(char *channel, char *nick, int flag)
{
    char tmpbuf[mybufsize/4];
    void (*func)()=(void(*)()) HandleDelayOp;

    snprintf(tmpbuf,sizeof(tmpbuf),"-INV %d %s %c %s",AutoOpDelay,channel,flag,nick);
    timercmd("FTIMER",tmpbuf,(char *) func);
}

/* Adds nick to delay notify list */
void AddDelayNotify(char *nick)
{
    char tmpbuf[mybufsize/4];
    void (*func)()=(void(*)()) HandleDelayNotify;

    snprintf(tmpbuf,sizeof(tmpbuf),"-INV 10 %s",nick);
    timercmd("FTIMER",tmpbuf,(char *) func);
}

/* Adds given server to server list */
#ifndef LITE
void AddServer(char *command, char *args, char *subargs)
{
    int port=0;
    int old_server=0;
    char *tmp;
    char *server;

    server=new_next_arg(args,&args);
    if (!(server && *server)) {
        PrintUsage("ADDS server[:port] or ADDS server [port]");
        return;
    }
    if ((tmp=index(server,':'))!=(char *) 0) *tmp++='\0';
    else tmp=new_next_arg(args,&args);
    if (!(tmp && *tmp)) port=6667;
    else {
        if (!isdigit(*tmp)) port=6667;
        else {
            port=atoi(tmp);
            if (port<1024) port=6667;
        }
    }
    old_server=from_server;
    add_to_server_list(server,port,(char *) 0,(char *) 0,(char *) 0,0);
    from_server=old_server;
    say("%s %d added to your server list",server,port);
}

/* Removes given server from server list */
void RemoveServer(char *command, char *args, char *subargs)
{
    int port=0;
    int old_server=0;
    int servernum=0;
    char *tmp;
    char *server;

    server=new_next_arg(args,&args);
    if (!(server && *server)) {
        PrintUsage("REMS server[:port] or REMS server [port]");
        return;
    }
    if ((tmp=index(server,':'))!=(char *) 0) *tmp++ = '\0';
    else tmp=new_next_arg(args,&args);
    if (!(tmp && *tmp)) port=6667;
    else {
        if (!isdigit(*tmp)) port=6667;
        else {
            port=atoi(tmp);
            if (port<1024) port=6667;
        }
    }
    old_server=from_server;
    if ((servernum=find_in_server_list(server,port,NULL))==-1)
        say("Couldn't find %s %d",server,port);
    else {
        server=server_list[servernum].name;
        if (server_list[servernum].connected || server_list[servernum].read>0)
            say("%s %d is connected or connection in progress. Not removed!",server,port);
        else {
            say("%s %d removed from your server list",server,port);
            remove_from_server_list(servernum);
        }
    }
    from_server=old_server;
}

/* Lists servers on server list */
void ListServers(char *command, char *args, char *subargs)
{
    int  i;
    char tmpbuf[mybufsize/8];

    say("List of servers on your server list");
    for (i = 0; i < number_of_servers; i++) {
        if (server_list[i].group)
            snprintf(tmpbuf, sizeof(tmpbuf), "  [%s]", server_list[i].group);
        else *tmpbuf = '\0';
        if (i != from_server) say("%c%-2d %s  %d%s",
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                                  server_list[i].enable_ssl ? '!' :
                                  (server_list[i].enable_ws ? 'W' : ' '),
#else
                                  server_list[i].enable_ws ? 'W' : ' ',
#endif
                                  i, server_list[i].name, server_list[i].port,
                                  tmpbuf);
        else say("%c%-2d %c%s%c  %d%s",
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                server_list[i].enable_ssl ? '!' :
                (server_list[i].enable_ws ? 'W' : ' '),
#else
                                  server_list[i].enable_ws ? 'W' : ' ',
#endif
                i, bold, server_list[i].name, bold, server_list[i].port,
                tmpbuf);
    }
}
#endif /* LITE */

/* Returns 1 if user is banned on channel, else 0 */
int IsBanned(char *userhost, char *channel, int server, ChannelList *tmpchan)
{
    int isbanned=0;
    ChannelList *chan;
    struct bans *tmpban;

    if (tmpchan) chan=tmpchan;
    else chan=lookup_channel(channel,server,0);
    if (chan) {
        for (tmpban=chan->banlist;tmpban;tmpban=tmpban->next)
            if (wild_match(userhost,tmpban->ban) || wild_match(tmpban->ban,userhost)) {
                if (tmpban->exception) return(0);
                isbanned=1;
            }
    }
    return(isbanned);
}

#ifdef CELE
/* Random signoff generator */
char *CeleSignoff(void)
{
    int num;
    int count;
    static char tmpbuf[mybufsize/8];
    char *reasons[]={
        "I will not hide behind the Fifth Amendment",
        "They are laughing at me, not with me",
        "I am not delightfully saucy",
        "I am not the new Dalai Lama",
        "I will not obey the voices in my head",
        "I was not touched \"there\" by an angel",
        "I will not sell my kidney on eBay",
        "The truth is not out there",
        "I will not celebrate meaningless milestones",
        "The Good Humor man can only be pushed so far",
        NULL
    };

    srand(time(0));
    for (count=0;reasons[count];count++);
    num=rand()%count;
    snprintf(tmpbuf,sizeof(tmpbuf),"%s %s",reasons[num],CelerityL);
    return(tmpbuf);
}
#else
/* Randomly picks sign off message */
char *PickSignOff(void)
{
    int  number;
    int  count=0;
    char *pointer=(char *) 0;
    char *filepath;
    char tmpbuf1[mybufsize];
    char tmpbuf2[mybufsize/2];
    static char tmpbuf3[mybufsize/2+1];
    FILE *fp;

    if (!NumberOfSignOffMsgs) return(NULL);
    srand(time((time_t *) 0));
    number=rand()%NumberOfSignOffMsgs+1;
    filepath=OpenCreateFile("ScrollZ.addon",0);
    if (filepath && (fp=fopen(filepath,"r"))) {
        while (readln(fp,tmpbuf1)) {
            pointer=tmpbuf1;
            NextArg(pointer,&pointer,tmpbuf2,sizeof(tmpbuf2));
            if (!my_stricmp("SIOFF",tmpbuf2)) count++;
            if (count==number) break;
        }
        fclose(fp);
        /* PATCHED (static analysis): pointer stays NULL if the
         * file had fewer lines than requested; don't dereference it. */
        if (!pointer)
            return (NULL);
        while (isspace(*pointer)) pointer++;
        strmcpy(tmpbuf3,pointer,mybufsize/2);
        return(tmpbuf3);
    }
    return(NULL);
}
#endif

#ifdef SCKICKS
/* Randomly picks scatter kick comment */
char *PickScatterKick(int number)
{
    int  count=0;
    char *pointer=(char *) 0;
    char *filepath;
    char tmpbuf1[mybufsize];
    char tmpbuf2[mybufsize/2];
    FILE *fp;

    if (!NumberOfScatterKicks) return(NULL);
    filepath=OpenCreateFile("ScrollZ.addon",0);
    if (filepath && (fp=fopen(filepath,"r"))) {
        while (readln(fp,tmpbuf1)) {
            pointer=tmpbuf1;
            NextArg(pointer,&pointer,tmpbuf2,sizeof(tmpbuf2));
            if (!my_stricmp("SKICK",tmpbuf2)) count++;
            if (count==number) break;
        }
        fclose(fp);
        /* PATCHED (static analysis): same NULL-pointer guard
         * as PickSignOff() above. */
        if (!pointer)
            return (NULL);
        while (isspace(*pointer)) pointer++;
        return(pointer);
    }
    return(NULL);
}
#endif

/* Clears tabkey list */
void ClearTab(char *command, char *args, char *subargs)
{
    int curserv=from_server;
    struct nicks *nickstr;
    struct nicks *nicklist;

    if (CheckServer(curserv)) {
        nicklist=server_list[curserv].nicklist;
        while (nicklist) {
            nickstr=nicklist;
            nicklist=nickstr->next;
            new_free(&(nickstr->nick));
            new_free(&nickstr);
        }
        server_list[curserv].nicklist=NULL;
        server_list[curserv].nickcur=NULL;
    }
}

#ifdef EXTRAS
/* Stores links info internally */
void LLook(char *command, char *args, char *subargs)
{
    int cnt=0;
    char *tmpstr;
    char *filename;
    char *filepath;
    char tmpbuf[mybufsize/2+1];
    FILE *fp;
    struct splitstr *tmpsplit;
    struct splitstr *tmpsplit1=NULL;
    time_t timenow=time((time_t *) 0);

    tmpstr=new_next_arg(args,&args);
    if (!(tmpstr && *tmpstr)) {
        if (timenow-LastLinks>=120 || !inSZLinks) {
            LastLinks=timenow;
            while (splitlist) {
                tmpsplit=splitlist;
                splitlist=splitlist->next;
                new_free(&(tmpsplit->servers));
                new_free(&tmpsplit);
            }
            inSZLinks=1;
            send_to_server("LINKS");
            say("Gathering links info from server");
        }
        else say("Wait till previous LINKS, LLOOK, LLOOKUP or MAP completes");
    }
    else {
        if (!my_strnicmp(tmpstr,"-LOAD",5)) {
            filename=new_next_arg(args,&args);
            if (filename && *filename) {
                filepath=OpenCreateFile(filename,0);
                if (filepath && (fp=fopen(filepath,"r"))) {
                    while (splitlist) {
                        tmpsplit=splitlist;
                        splitlist=splitlist->next;
                        new_free(&(tmpsplit->servers));
                        new_free(&tmpsplit);
                    }
                    while (fgets(tmpbuf,mybufsize/2,fp)) {
                        if (strlen(tmpbuf) && tmpbuf[strlen(tmpbuf)-1]=='\n')
                            tmpbuf[strlen(tmpbuf)-1]='\0';
                        if (!(*tmpbuf)) continue;
                        cnt++;
                        tmpsplit=(struct splitstr *) new_malloc(sizeof(struct splitstr));
                        if (tmpsplit) {
                            tmpsplit->next=NULL;
                            tmpsplit->servers=NULL;
                            malloc_strcpy(&(tmpsplit->servers),tmpbuf);
                            if (tmpsplit1) {
                                tmpsplit1->next=tmpsplit;
                                tmpsplit1=tmpsplit;
                            }
                            else {
                                splitlist=tmpsplit;
                                tmpsplit1=splitlist;
                            }
                        }
                        else {
                            say("Can't store info, malloc failed");
                            break;
                        }
                    }
                    fclose(fp);
                    say("Loaded links info from file %s (%d servers)",filename,cnt);
                }
                else say("Can't open file %s for reading",filename);
                return;
            }
        }
        else if (!my_strnicmp(tmpstr,"-SAVE",5)) {
            if (!splitlist) {
                say("Do /LLOOK first");
                return;
            }
            filename=new_next_arg(args,&args);
            if (filename && *filename) {
                filepath=OpenCreateFile(filename,1);
                /* PATCHED (static analysis): check filepath
                 * before unlink() dereferenced it. */
                if (filepath)
                    unlink(filepath);
                if (filepath && (fp=fopen(filepath,"w"))) {
                    for (tmpsplit=splitlist;tmpsplit;tmpsplit=tmpsplit->next) {
                        fprintf(fp,"%s\n",tmpsplit->servers);
                        cnt++;
                    }
                    fclose(fp);
                    say("Saved links info to file %s (%d servers)",filename,cnt);
                }
                else say("Can't open file %s for reading",filename);
                return;
            }
        }
        PrintUsage("LLOOK [-LOAD filename|-SAVE filename]");
    }
}

/* Compares links info against one stored internally */
void LLookUp(char *command, char *args, char *subargs)
{
    time_t timenow=time((time_t *) 0);
    struct splitstr *tmpsplit;

    if (splitlist) {
        if (timenow-LastLinks>=120 || !inSZLinks) {
            LastLinks=timenow;
            while (splitlist1) {
                tmpsplit=splitlist1;
                splitlist1=splitlist1->next;
                new_free(&(tmpsplit->servers));
                new_free(&tmpsplit);
            }
            inSZLinks=2;
            send_to_server("LINKS");
            say("Gathering links info from server");
        }
        else say("Wait till previous LINKS, LLOOK, LLOOKUP or MAP completes");
    }
    else say("Do /LLOOK first");
}

/* This handles links reply from server */
void HandleLinks(char *servers)
{
    int  found1,found2;
    char *tmpstr=(char *) 0;
    char tmpbuf[mybufsize/4];
    struct splitstr *tmp1,*tmp2,*tmpsplit;

    if (inSZLinks) {
        tmp1=(struct splitstr *) new_malloc(sizeof(struct splitstr));
        tmp2=(struct splitstr *) new_malloc(sizeof(struct splitstr));
        if (tmp1 && tmp2) {
            tmpstr=servers;
            tmp1->next=tmp2;
            tmp2->next=NULL;
            tmp1->servers=NULL;
            tmp2->servers=NULL;
            NextArg(tmpstr,&tmpstr,tmpbuf,sizeof(tmpbuf));
            malloc_strcpy(&(tmp1->servers),tmpbuf);
            NextArg(tmpstr,&tmpstr,tmpbuf,sizeof(tmpbuf));
            malloc_strcat(&(tmp2->servers),tmpbuf);
            if (inSZLinks==1) {
                found1=0;
                found2=0;
                tmpsplit=splitlist;
                while (tmpsplit) {
                    if (!my_stricmp(tmp1->servers,tmpsplit->servers)) found1=1;
                    if (!my_stricmp(tmp2->servers,tmpsplit->servers)) found2=1;
                    tmpsplit=tmpsplit->next;
                    if (found1 && found2) break;
                }
                if (found1 && !found2) {
                    new_free(&(tmp1->servers));
                    new_free(&tmp1);
                    tmp1=tmp2;
                    tmp2=NULL;
                }
                if (!found1 && found2) {
                    new_free(&(tmp2->servers));
                    new_free(&tmp2);
                    tmp1->next=NULL;
                }
                if (found1 && found2) {
                    new_free(&(tmp1->servers));
                    new_free(&tmp1);
                    new_free(&(tmp2->servers));
                    new_free(&tmp2);
                    return;
                }
                if (!splitlist) splitlist=tmp1;
                else {
                    tmpsplit=splitlist;
                    while (tmpsplit->next) tmpsplit=tmpsplit->next;
                    tmpsplit->next=tmp1;
                }
            }
            else {
                found1=0;
                found2=0;
                tmpsplit=splitlist1;
                while (tmpsplit) {
                    if (!my_stricmp(tmp1->servers,tmpsplit->servers)) found1=1;
                    if (!my_stricmp(tmp2->servers,tmpsplit->servers)) found2=1;
                    tmpsplit=tmpsplit->next;
                    if (found1 && found2) break;
                }
                if (found1 && !found2) {
                    new_free(&(tmp1->servers));
                    new_free(&tmp1);
                    tmp1=tmp2;
                    tmp2=NULL;
                }
                if (!found1 && found2) {
                    new_free(&(tmp2->servers));
                    new_free(&tmp2);
                    tmp1->next=NULL;
                }
                if (found1 && found2) {
                    new_free(&(tmp1->servers));
                    new_free(&tmp1);
                    new_free(&(tmp2->servers));
                    new_free(&tmp2);
                    return;
                }
                if (!splitlist1) splitlist1=tmp1;
                else {
                    tmpsplit=splitlist1;
                    while (tmpsplit->next) tmpsplit=tmpsplit->next;
                    tmpsplit->next=tmp1;
                }
            }
        }
    }
}

/* Prints all servers missing from links info */
void ListSplitedServers(void)
{
    int found;
    struct splitstr *tmp,*tmpsplit;

    say("Missing servers in links info");
    tmpsplit=splitlist;
    while (tmpsplit) {
        found=0;
        tmp=splitlist1;
        while (tmp && !found) {
            if (!my_stricmp(tmpsplit->servers,tmp->servers)) found=1;
            tmp=tmp->next;
        }
        if (!found) say("%s",tmpsplit->servers);
        tmpsplit=tmpsplit->next;
    }
    say("End of missing servers list");
    say("New servers in links info");
    for (tmpsplit=splitlist1;tmpsplit;tmpsplit=tmpsplit->next) {
        found=0;
        for (tmp=splitlist;tmp;tmp=tmp->next)
            if (!my_stricmp(tmpsplit->servers,tmp->servers)) found=1;
        if (!found) say("%s",tmpsplit->servers);
    }
    say("End of new servers list");
}
#endif

/* This will show the sucker that last killed you */
void ShowKill(char *command, char *args, char *subargs)
{
    if (WhoKilled) say("%s", WhoKilled);
    else say("You haven't been killed so far");
}
