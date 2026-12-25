/*
 * server.c: Things dealing with server connections, etc.
 *
 * Written By Michael Sandrof
 *
 * Copyright (c) 1990 Michael Sandrof.
 * Copyright (c) 1991, 1992 Troy Rollo.
 * Copyright (c) 1992-2003 Matthew R. Green.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. The name of the author may not be used to endorse or promote products
 *    derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHORS ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 * BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
 * AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 *
 * $Id: server.c,v 1.69 2009-12-21 15:24:07 f Exp $
 */

#include "irc.h"

#ifdef ESIX
# include <lan/net_types.h>
#endif /* ESIX */

#ifdef HAVE_SYS_UN_H
# include <sys/un.h>

int	connect_to_unix _((int, char *));
#endif /* HAVE_SYS_UN_H */

/**** inet_pton()/address helpers for certificate name
	 * matching (peer_cert_matches_name()). ****/
#include <arpa/inet.h>
#include <netinet/in.h>

#include "server.h"
#include "sasl.h"
#include "screen.h"
#include "ircaux.h"
#include "whois.h"
#include "lastlog.h"
#include "exec.h"
#include "window.h"
#include "output.h"
#include "names.h"
#include "parse.h"
#include "list.h"
#include "newio.h"
#include "vars.h"
#include "hook.h"

/**************************** PATCHED by Flier ******************************/
#ifdef HAVE_SSL
#include <errno.h>
#include <gnutls/x509.h>
#endif

#include "myvars.h"
#include "trace.h"
/**** WebSocket (IRCv3 ws://) support ****/
#include "websocket.h"

extern void HandleClosedConn _((int, char *));
extern int  CheckServer _((int));
extern void ChannelLogReportAll _((char *, ChannelList *));
extern char *OpenCreateFile _((char *, int));
extern char *FormatServerName _((char *));

#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
int SSLconnect = 0;
#endif
/**** WebSocket (IRCv3 ws://) support ******************************
	 * Set by /server when a ws:// URI is given; consumed by
	 * connect_to_server_direct().
	 **************************************************************/
int WSconnect = 0;
/* Request path from the ws[s]://host/path of the pending /server command,
   consumed together with WSconnect by connect_to_server_direct(). */
static char WSpath[WS_MAX_PATH + 1];
/**** WebSocket (IRCv3 wss://) support *****************************
	 * Set by /server when a wss:// URI is given: the connection is
	 * upgraded to TLS (before the WebSocket handshake) and defaults
	 * to port 443 when no port is given.
	 **************************************************************/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
int WSSconnect = 0;
#endif
/****************************************************************************/

static	void	add_to_server_buffer _((int, char *));
static	void	login_to_server _((int));
static	int	connect_to_server_direct _((char *, int, char *, char *));
static	int	connect_to_server_process _((char *, int, char *, char *));
static	void	irc2_login_to_server _((int));

/*
 * Don't want to start ircio by default...
 */
	int	using_server_process = 0;

/* server_list: the list of servers that the user can connect to,etc */
	Server	*server_list = (Server *) 0;

/* number_of_servers: in the server list */
	int	number_of_servers = 0;

/* server_group_list:  list of server groups */
	SGroup	*server_group_list = (SGroup *) 0;

extern	WhoisQueue	*WQ_head;
extern	WhoisQueue	*WQ_tail;

	int	primary_server = -1;
	int	from_server = -1;
	int	attempting_to_connect = 0;
	int	never_connected = 1;		/* true until first connection
						 * is made */
	int	connected_to_server = 0;	/* true when connection is
						 * confirmed */
	char	*connect_next_nick;
	char	*connect_next_password;
	int	parsing_server_index = -1;

extern	int	dgets_errno;

#define DEFAULT_SERVER_VER Server2_8

/*
 * close_server: Given an index into the server list, this closes the
 * connection to the corresponding server.  It does no checking on the
 * validity of the index.  It also first sends a "QUIT" to the server being
 * closed
 */
void
close_server(int server_index, char *message)
{
	char	buffer[BIG_BUFFER_SIZE+1];
	int	i,
		min,
		max;
/**************************** Patched by Flier ******************************/
        int     wasconnected = 0;
/****************************************************************************/

	if (server_index == -1)
	{
		min = 0;
		max = number_of_servers;
	}
	else
	{
		min = server_index;
		max = server_index + 1;
	}
	for (i = min; i < max; i++)
	{
		int	old_server = from_server;

		if (server_list[i].flags & CLOSE_PENDING)
			continue;

		if (waiting)
			irc_io_loop = 0;
		if (i == primary_server)
			clean_whois_queue();

		from_server = -1;
		mark_not_connected(i);
		from_server = old_server;

/**************************** PATCHED by Flier ******************************/
                wasconnected = server_list[i].connected;
/****************************************************************************/
		server_list[i].operator = 0;
		server_list[i].connected = 0;
		server_list[i].buffer = (char *) 0;
 		server_list[i].flags = SERVER_2_6_2;
/**************************** PATCHED by Flier ******************************/
 		server_list[i].umodeflags = 0;
 		server_list[i].umodeflags2 = 0;
		/**** PATCHED by Flier: SASL cleanup on disconnect ****/
		sasl_free(i);
	/****************************************************************************/
                if (server_list[i].ConnectTime) {
                    int timedays, timehours, timeminutes;
                    time_t timediff = time((time_t *) 0) - server_list[i].ConnectTime;

                    timedays = timediff / 86400;
                    timehours = (timediff / 3600) % 24;
                    timeminutes = (timediff / 60) % 60;
                    say("You were connected to server %s for %dd %02dh %02dm",
                        get_server_name(i), timedays, timehours, timeminutes);
                    Trace(SZ_TRACE_CONNECT, "connection to server %s:%d closed",
                          get_server_name(i), server_list[i].port);
                    TraceServerInfo(2, 1);
                    server_list[i].ConnectTime = 0;
                    ChannelLogReportAll("ended", server_list[i].chan_list);
                }
                else {
                    Trace(SZ_TRACE_CONNECT, "server %s:%d closed",
                          get_server_name(i), server_list[i].port);
                    TraceServerInfo(2, 1);
                }
/****************************************************************************/
		if (-1 != server_list[i].write)
		{
			if (message && *message)
			{
				snprintf(buffer, sizeof buffer, "QUIT :%s\n", message);
/**** WebSocket (IRCv3 ws://) support ****/
				if (server_list[i].ws_mode && server_list[i].ws)
					ws_send_line(server_list[i].ws, buffer);
				else
				{
/**** Patched by Flier ******************************/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                                if (wasconnected && server_list[i].enable_ssl) {
#if defined(HAVE_SSL)
                                    if (server_list[i].session && gnutls_transport_get_ptr(server_list[i].session))
                                        gnutls_record_send(server_list[i].session,
                                                           buffer, strlen(buffer));
#elif defined(HAVE_OPENSSL)
                                    if (server_list[i].ssl_fd)
                                        SSL_write(server_list[i].ssl_fd, buffer, strlen(buffer));

#endif
                                }
                                else
#endif
/****************************************************************************/
				send(server_list[i].write, buffer, strlen(buffer), 0);
				}
			}
/**** WebSocket (IRCv3 ws://) support ******************************
				 * Send the close frame (best effort) and release the
				 * WebSocket state before the fd is closed below.
				 * ws_mode is intentionally kept so that reconnects
				 * re-establish the WebSocket transport.
				 ********************************************************/
			if (server_list[i].ws_mode && server_list[i].ws)
			{
				ws_close(server_list[i].ws);
				ws_free(server_list[i].ws);
				server_list[i].ws = (WebSocket *) 0;
			}
/****************************************************************************/
			new_close(server_list[i].write);
			if (server_list[i].write == server_list[i].read)
				server_list[i].read = -1;
			server_list[i].write = -1;
		}
		if (-1 != server_list[i].read)
		{
			new_close(server_list[i].read);
			server_list[i].read = -1;
		}
		if (-1 != server_list[i].pid)
		{
			kill(server_list[i].pid, SIGKILL);
			server_list[i].pid = (pid_t) -1;
		}
/**************************** Patched by Flier ******************************/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                if (server_list[i].enable_ssl) {
#if defined(HAVE_SSL)
                    if (server_list[i].session && gnutls_transport_get_ptr(server_list[i].session)) {
                        gnutls_bye(server_list[i].session, GNUTLS_SHUT_RDWR);
                        gnutls_deinit(server_list[i].session);
                        gnutls_certificate_free_credentials(server_list[i].xcred);
                        server_list[i].session = NULL;
                        server_list[i].xcred = NULL;
                    }
#elif defined(HAVE_OPENSSL)
                    if (server_list[i].ssl_fd) {
                        SSL_shutdown(server_list[i].ssl_fd);
                        server_list[i].ssl_fd = NULL;
                        server_list[i].ctx = NULL;
                    }
#endif
                }
#endif
/****************************************************************************/
	}
}

/*
 * set_server_bits: Sets the proper bits in the fd_set structure according to
 * which servers in the server list have currently active read descriptors.
 */

void
set_server_bits(fd_set *rd, fd_set *wd)
{
	int	i;

	for (i = 0; i < number_of_servers; i++)
	{
		if (server_list[i].read != -1)
			FD_SET(server_list[i].read, rd);
#ifdef NON_BLOCKING_CONNECTS
		if (!(server_list[i].flags & (LOGGED_IN|CLOSE_PENDING)) &&
		    server_list[i].write != -1)
			FD_SET(server_list[i].write, wd);
#endif
	}
}

/*
 * ws_lines_queued: 1 if server j is a WebSocket connection with
 * complete IRC lines already decoded in the WebSocket line FIFO.
 * These lines are invisible to select() on the socket (their bytes
 * were consumed in the previous read), so the event loop must poll
 * this to drain them without waiting for the next wakeup.
 */
int
ws_lines_queued(int j)
{
	WebSocket *wsp;

	if (j < 0 || j >= number_of_servers)
		return 0;
	if (!server_list[j].ws_mode || !(wsp = server_list[j].ws))
		return 0;
	return (wsp->line_head < wsp->nlines);
}

/*
 * server_lines_queued: 1 if any server has queued WebSocket lines.
 */
int
server_lines_queued(void)
{
	int i;

	for (i = 0; i < number_of_servers; i++)
		if (ws_lines_queued(i))
			return 1;
	return 0;
}

/*
 * do_server: check the given fd_set against the currently open servers in
 * the server list.  If one have information available to be read, it is read
 * and and parsed appropriately.  If an EOF is detected from an open server,
 * one of two things occurs. 1) If the server was the primary server,
 * get_connected() is called to maintain the connection status of the user.
 * 2) If the server wasn't a primary server, connect_to_server() is called to
 * try to keep that connection alive.
 */
void
do_server(fd_set *rd, fd_set *wd)
{
	char	lbuf[BIG_BUFFER_SIZE + 1];
	int	des, j;
	static	int	times = 0;
	int	old_timeout;
	Win_Trav stuff;
	Window *tmp;
/**************************** PATCHED by Flier ******************************/
        char tmpbuf[mybufsize / 4];
/****************************************************************************/

	for (j = 0; j < number_of_servers && !break_io_processing; j++)
	{
#ifdef NON_BLOCKING_CONNECTS
		/*
		 *	deraadt@theos.com suggests that every fd awaiting connection
		 *	should be run at this point.
		 */
		if ((des = server_list[j].write) != -1 && /*FD_ISSET(des, wd) && */
		    !(server_list[j].flags & LOGGED_IN)) {
			struct sockaddr_in sa;
			int salen = sizeof(struct sockaddr_in);

			if (getpeername(server_list[j].write, (struct sockaddr *) &sa, &salen) != -1)
				login_to_server((from_server = j));
		}
#endif
		/*
		 * Also process servers with lines already queued in the
		 * WebSocket layer: select() cleared their fd bit (no new
		 * socket data), but complete IRC lines are still waiting
		 * in userspace and must not stall until the next wakeup.
		 */
		if ((des = server_list[j].read) != -1 &&
		    (FD_ISSET(des, rd) || ws_lines_queued(j)))
		{
			int	junk;
			int	ws_read = 0;
			char 	*bufptr;
			char	*s;
			int	i = j;
			size_t	len;

			from_server = i;
			old_timeout = dgets_timeout(1);
			s = server_list[from_server].buffer;
 			bufptr = lbuf;
			if (s && *s)
			{
				len = strlen(s);
				if (len > BIG_BUFFER_SIZE)
					len = BIG_BUFFER_SIZE;
 				memcpy(lbuf, s, len);
				lbuf[len] = '\0';
				bufptr += len;
			}
			else
				len = 0;
			if (len >= BIG_BUFFER_SIZE)
				goto buffer_is_full_hack;	/* XXX? */
/**** WebSocket (IRCv3 ws://) support ******************************
			 * Read path: one WebSocket message == one IRC line.
			 * ws_read_line() keeps any partial frame in the
			 * WebSocket state, so (unlike dgets()) there is
			 * nothing to save back into server_list[].buffer.
			 * When no complete line is queued yet, peek at the
			 * socket first (same 1s budget dgets() would use
			 * via dgets_timeout()) so a partial frame can never
			 * block the event loop inside a blocking read().
		 ************************************************************/
			if (server_list[from_server].ws_mode && server_list[from_server].ws)
			{
				WebSocket *wsp = server_list[from_server].ws;

				ws_read = 1;
				/*
				 * For wss:// decrypted data can sit in the
				 * TLS layer's buffers, which select() on
				 * the fd does not reveal; only peek when
				 * the line queue is empty and nothing is
				 * pending in the TLS layer.
				 */
				if (wsp->line_head >= wsp->nlines &&
				    wsp->rxlen <= wsp->rxoff &&
				    (!wsp->ssl_pending ||
				     !wsp->ssl_pending(wsp->ssl_handle)))
				{
					fd_set	prd;
					struct timeval tv;

					FD_ZERO(&prd);
					FD_SET(des, &prd);
					tv.tv_sec = 1;
					tv.tv_usec = 0;
					if (select(des + 1, &prd, 0, 0, &tv) <= 0)
					{
						junk = -1;	/* nothing new, like a dgets() timeout */
						goto ws_read_done;
					}
				}
				junk = (int) ws_read_line(wsp, bufptr,
					(size_t) (BIG_BUFFER_SIZE - len));
				if (junk < 0 && wsp->state == WS_STATE_CLOSED)
					junk = 0;	/* dead connection: close it */
				if (junk <= 0)
					dgets_errno = -1;	/* sensible "closed" message */
			}
			else
/**** WebSocket (IRCv3 ws://) read path end ************************/
/**************************** PATCHED by Flier ******************************/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
				if (server_list[from_server].enable_ssl)
					junk = SSL_dgets(bufptr, BIG_BUFFER_SIZE - len, des,
#if defined(HAVE_SSL)
									 &server_list[from_server].session);
#elif defined(HAVE_OPENSSL)
									 server_list[from_server].ssl_fd);
#endif
				else
#endif /* HAVE_SSL */
/****************************************************************************/
				junk = dgets(bufptr, BIG_BUFFER_SIZE - len, des, (char *) 0);
ws_read_done:
			(void) dgets_timeout(old_timeout);
			switch (junk)
			{
			case -1:
				if (!ws_read)
					add_to_server_buffer(from_server, lbuf);
				goto real_continue;
			case 0:
			{
#ifdef NON_BLOCKING_CONNECTS
				int	old_serv = server_list[i].close_serv;
			/* Get this here before close_server() clears it -Sol */
				int	logged_in = server_list[i].flags & LOGGED_IN;
#endif /* NON_BLOCKING_CONNECTS */

				close_server(i, empty_string);
/**************************** Patched by Flier ******************************/
                                /* to force window activity */
                                save_message_from();
                                message_from((char *) 0, LOG_CRAP);
                                /* bug when server closed connection before
                                   we connected - in that case client reported
                                   non standard version which is wrong */
                                if (attempting_to_connect > 0)
                                    attempting_to_connect--;
/****************************************************************************/
				say("Connection closed from %s: %s", server_list[i].name,
					dgets_errno == -1 ? "Remote end closed connection" : strerror(dgets_errno));
/**************************** Patched by Flier ******************************/
                                restore_message_from();
				snprintf(tmpbuf,sizeof(tmpbuf),"Connection closed from %s: %s", server_list[i].name,
					dgets_errno == -1 ? "Remote end closed connection" : strerror(dgets_errno));
                                HandleClosedConn(i, tmpbuf);
/****************************************************************************/
				server_list[i].read = server_list[i].write = -1;
#ifdef NON_BLOCKING_CONNECTS
				if (!logged_in)
				{
					if (old_serv == i)	/* a hack?  you bet */
						goto a_hack;
					if (old_serv != -1 && (server_list[old_serv].flags & CLOSE_PENDING))
					{
						say("Connection to server %s resumed...", server_list[old_serv].name);
						server_list[i].close_serv = -1;
						server_list[old_serv].flags &= ~(CLOSE_PENDING|CLEAR_PENDING);
						server_list[old_serv].flags |= LOGGED_IN;
						server_list[old_serv].connected = 1;
						stuff.flag = 1;
						while ((tmp = window_traverse(&stuff)))
							if (tmp->server == i)
							{
								window_set_server(tmp->refnum, old_serv, WIN_ALL);
								break;
							}
					}
					window_check_servers();
					break;
				}
a_hack:
#endif /* NON_BLOCKING_CONNECTS */
				if (i == primary_server)
				{
					if (server_list[i].eof)
					{
						say("Unable to connect to server %s",
							server_list[i].name);
						if (i == number_of_servers - 1)
  						{
							clean_whois_queue();
							window_check_servers();
							if (!connected_to_server)
								say("Use /SERVER to connect to a server");
							times = 0;
						}
						else
/**************************** Patched by Flier ******************************/
                                                    if (get_int_var(AUTO_RECONNECT_VAR))
/****************************************************************************/
							get_connected(++i, 0);
					}
					else
					{
						if (times++ > 1)
						{
							clean_whois_queue();
							window_check_servers();
							if (!connected_to_server);
								say("Use /SERVER to connect to a server");
							times = 0;
  						}
						else
/**************************** Patched by Flier ******************************/
                                                    if (get_int_var(AUTO_RECONNECT_VAR))
/****************************************************************************/
							get_connected(i, 0);
					}
				}
				else if (server_list[i].eof)
				{
					say("Connection to server %s lost.", server_list[i].name);
					clean_whois_queue();
					window_check_servers();
				}
				else
				{
/**************************** Patched by Flier ******************************/
					/*if (connect_to_server(server_list[i].name, server_list[i].port, server_list[i].nickname, -1)) {*/
				        if (get_int_var(AUTO_RECONNECT_VAR) && connect_to_server(server_list[i].name, server_list[i].port, server_list[i].nickname, server_list[i].group, -1)) {
/****************************************************************************/
						say("Connection to server %s lost.", server_list[i].name);
						clean_whois_queue();
						window_check_servers();
					}
				}
				server_list[i].eof = 1;
				break;
			}
			default:
buffer_is_full_hack:
 				{
 					int	old_psi = parsing_server_index;

  					parsing_server_index = i;
 					server_list[parsing_server_index].parse_server(lbuf);
  					new_free(&server_list[i].buffer);
 					parsing_server_index = old_psi;
  					break;
  				}
                        }
real_continue:
			from_server = primary_server;
		}
	}
}

/*
 * find_in_server_list: given a server name, this tries to match it against
 * names in the server list, returning the index into the list if found, or
 * -1 if not found
 */
extern	int
find_in_server_list(char *server, int port, char *nick)
{
	int	i, maybe = -1;
	size_t	len;
#ifdef INET6
        char    *savename = NULL;
#endif

	len = strlen(server);
#ifdef INET6
        if (server && (*server == '[')) {
            char *ename;

            if ((ename = index(server, ']'))) {
                server++;
                *ename = '\0';
                savename = ename;
                len = len - 2; /* we dropped [] */
            }
        }
#endif
	for (i = 0; i < number_of_servers; i++)
	{
		if (port && server_list[i].port &&
		    port != server_list[i].port)
			continue;

		if (my_strnicmp(server, server_list[i].name, len) != 0)
			continue;

		if (nick)
		{
			if (server_list[i].nickname == NULL)
			{
				maybe = i;
				continue;
			}
			if (my_stricmp(server_list[i].nickname, nick))
				continue;
		}
		maybe = i;
		break;
	}
#ifdef INET6
        if (savename) *savename = ']';
#endif
	return (maybe);
}

/*
 * parse_server_index:  given a string, this checks if it's a number, and if
 * so checks it validity as a server index.  Otherwise -1 is returned
 */
int
parse_server_index(char *str)
{
	int	i;

	if (is_number(str))
	{
		i = atoi(str);
		if ((i >= 0) && (i < number_of_servers))
			return (i);
	}
	return (-1);
}

/*
 * add_to_server_list: adds the given server to the server_list.  If the
 * server is already in the server list it is not re-added... however, if the
 * overwrite flag is true, the port and passwords are updated to the values
 * passes.  If the server is not on the list, it is added to the end. In
 * either case, the server is made the current server.
 */
void
add_to_server_list(char *server, int port, char *password, char *nick, char *group, int overwrite)
{
	int	i;

/**************************** PATCHED by Flier ******************************/
        Trace(SZ_TRACE_SERVER, "adding server %s:%d", FormatServerName(server), port);
        TraceServerInfo(2, 0);
/****************************************************************************/
	if ((from_server = find_in_server_list(server, port, nick)) == -1)
	{
                Trace(SZ_TRACE_SERVER, "server not found");
		from_server = number_of_servers++;
		if (server_list)
			server_list = (Server *) new_realloc((char *) server_list, number_of_servers * sizeof(Server));
		else
			server_list = (Server *) new_malloc(number_of_servers * sizeof(Server));
		server_list[from_server].name = (char *) 0;
		server_list[from_server].itsname = (char *) 0;
		server_list[from_server].password = (char *) 0;
		server_list[from_server].away = (char *) 0;
		server_list[from_server].version_string = (char *) 0;
		server_list[from_server].operator = 0;
		server_list[from_server].read = -1;
		server_list[from_server].write = -1;
/**** WebSocket (IRCv3 ws://) support ****/
		server_list[from_server].ws_mode = 0;
		server_list[from_server].enable_ws = 0;
		server_list[from_server].ws = (WebSocket *) 0;
		server_list[from_server].ws_path = (char *) 0;
/****************************************************************************/
/**** PATCHED by Flier: SASL (RFC 4422) client authentication ****/
		server_list[from_server].sasl_state = SASL_OFF;
		server_list[from_server].sasl = (struct SaslCtx *) 0;
/****************************************************************************/
		server_list[from_server].pid = -1;
		server_list[from_server].version = DEFAULT_SERVER_VER;	/* default */
		server_list[from_server].whois = 0;
		server_list[from_server].flags = SERVER_2_6_2;
/**************************** PATCHED by Flier ******************************/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                server_list[from_server].enable_ssl = 0;
#if defined(HAVE_SSL)
                server_list[from_server].session = NULL;
                server_list[from_server].xcred = NULL;
#elif defined(HAVE_OPENSSL)
                server_list[from_server].ssl_fd = NULL;
                server_list[from_server].ctx = NULL;
#endif
                /* this is true only when adding server(s) from a command line */
                if (*server == '!') {
                    server++;
                    server_list[from_server].enable_ssl = 1;
                }
#endif
                server_list[from_server].umodeflags = 0;
                server_list[from_server].umodeflags2 = 0;
                server_list[from_server].LastMessage = NULL;
                server_list[from_server].LastNotice = NULL;
                server_list[from_server].LastMessageSent = NULL;
                server_list[from_server].LastNoticeSent = NULL;
                server_list[from_server].LastJoin = NULL;
                malloc_strcpy(&(server_list[from_server].LastJoin), "none yet");
                server_list[from_server].arcur = NULL;
                server_list[from_server].arlist = NULL;
                server_list[from_server].nickcur = NULL;
                server_list[from_server].nicklist = NULL;
                server_list[from_server].ConnectTime = 0;
                server_list[from_server].ChanPendingList = NULL;
                server_list[from_server].compl_last = NULL;
                server_list[from_server].compl_next = NULL;
                server_list[from_server].compl_channel = NULL;
/****************************************************************************/
		server_list[from_server].nickname = (char *) 0;
		server_list[from_server].group = (char *) 0;
		server_list[from_server].connected = 0;
		server_list[from_server].eof = 0;
		server_list[from_server].motd = 1;
		server_list[from_server].chan_list = (ChannelList *) 0;
		malloc_strcpy(&(server_list[from_server].name), server);
		if (password && *password)
			malloc_strcpy(&(server_list[from_server].password),
				password);
		if (nick && *nick)
			malloc_strcpy(&(server_list[from_server].nickname),
				nick);
		if (group && *group)
			malloc_strcpy(&(server_list[from_server].group),
				group);
		server_list[from_server].port = port;
		server_list[from_server].WQ_head = (WhoisQueue *) 0;
		server_list[from_server].WQ_tail = (WhoisQueue *) 0;
		server_list[from_server].whois_stuff.nick = (char *) 0;
		server_list[from_server].whois_stuff.user = (char *) 0;
		server_list[from_server].whois_stuff.host = (char *) 0;
		server_list[from_server].whois_stuff.channel = (char *) 0;
		server_list[from_server].whois_stuff.channels = (char *) 0;
		server_list[from_server].whois_stuff.name = (char *) 0;
		server_list[from_server].whois_stuff.server = (char *) 0;
		server_list[from_server].whois_stuff.server_stuff = (char *) 0;
		server_list[from_server].whois_stuff.away = (char *) 0;
		server_list[from_server].whois_stuff.oper = 0;
		server_list[from_server].whois_stuff.chop = 0;
		server_list[from_server].whois_stuff.not_on = 0;
		server_list[from_server].buffer = (char *) 0;
		server_list[from_server].close_serv = -1;
		server_list[from_server].local_addr.s_addr = 0;
		server_list[from_server].parse_server = irc2_parse_server;
		server_list[from_server].ctcp_last_reply_time = 0;
		server_list[from_server].ctcp_flood_time = 0;
		server_list[from_server].ctcp_backlog_size = get_int_var(CTCP_REPLY_BACKLOG_SECONDS_VAR);
		server_list[from_server].ctcp_send_size =
			(int *)new_malloc(server_list[from_server].ctcp_backlog_size*sizeof(int));

		for(i = 0; i<server_list[from_server].ctcp_backlog_size; i++)
			server_list[from_server].ctcp_send_size[i] = 0;
	}
	else
	{
                Trace(SZ_TRACE_SERVER, "server found at %d", from_server);
		if (overwrite)
		{
			server_list[from_server].port = port;
			if (password)
			{
				if (*password)
					malloc_strcpy(&(server_list[from_server].password), password);
				else
					new_free(&(server_list[from_server].password));
			}
			if (nick && *nick)
				malloc_strcpy(&(server_list[from_server].nickname), nick);
			if (group && *group)
				malloc_strcpy(&(server_list[from_server].group), group);
		}
		if ((int) strlen(server) > (int) strlen(server_list[from_server].name))
			malloc_strcpy(&(server_list[from_server].name), server);
	}
/**************************** PATCHED by Flier ******************************/
    Trace(SZ_TRACE_SERVER, "server added at %d", from_server);
    TraceServerInfo(2, 1);
/****************************************************************************/
}

extern  void
ctcp_reply_backlog_change(int s)
{
	int	i, j, delta;

	if (s <= 0)
		s = 1;
	if (server_list)
	{
		for (i = 0; i < number_of_servers; i++)
		{
			delta = s - server_list[i].ctcp_backlog_size;

			if (delta)
			{
				server_list[i].ctcp_send_size =
					(int *)new_realloc((void *)(server_list[i].ctcp_send_size), s*sizeof(int));
				for(j = server_list[i].ctcp_backlog_size; j < s; j++)
					server_list[i].ctcp_send_size[j] = 0;
				server_list[i].ctcp_backlog_size = s;
			}
		}
	}
}

extern	void
remove_from_server_list(int i)
{
	int	old_server = from_server,
		flag = 1;
	Window	*tmp;
/**************************** PATCHED by Flier ******************************/
        struct  nicks *tmpnick, *tmpnickfree;
        ChannelList *tmpchan, *tmpchanfree;
/****************************************************************************/

	from_server = i;
	clean_whois_queue();
	from_server = old_server;

/**************************** PATCHED by Flier ******************************/
    Trace(SZ_TRACE_SERVER, "removing server %d) %s:%d",
          i, get_server_name(i), server_list[i].port);
    TraceServerInfo(2, 0);
/****************************************************************************/

	close_server(i, (u_char *) 0);

	if (server_list[i].name)
		new_free(&server_list[i].name);
	if (server_list[i].itsname)
		new_free(&server_list[i].itsname);
	if (server_list[i].ws_path)
		new_free(&server_list[i].ws_path);
	if (server_list[i].password)
		new_free(&server_list[i].password);
	if (server_list[i].group)
		new_free(&server_list[i].group);
	if (server_list[i].away)
		new_free(&server_list[i].away);
	if (server_list[i].version_string)
		new_free(&server_list[i].version_string);
	if (server_list[i].nickname)
		new_free(&server_list[i].nickname);
	if (server_list[i].whois_stuff.nick)
		new_free(&server_list[i].whois_stuff.nick);
	if (server_list[i].whois_stuff.user)
		new_free(&server_list[i].whois_stuff.user);
	if (server_list[i].whois_stuff.host)
		new_free(&server_list[i].whois_stuff.host);
	if (server_list[i].whois_stuff.channel)
		new_free(&server_list[i].whois_stuff.channel);
	if (server_list[i].whois_stuff.channels)
		new_free(&server_list[i].whois_stuff.channels);
	if (server_list[i].whois_stuff.name)
		new_free(&server_list[i].whois_stuff.name);
	if (server_list[i].whois_stuff.server)
		new_free(&server_list[i].whois_stuff.server);
	if (server_list[i].whois_stuff.server_stuff)
		new_free(&server_list[i].whois_stuff.server_stuff);
	if (server_list[i].ctcp_send_size)
		new_free(&server_list[i].ctcp_send_size);
/**************************** PATCHED by Flier ******************************/
#if defined(HAVE_OPENSSL)
        SSL_CTX_free(server_list[i].ctx);
#endif
        if (server_list[i].LastMessage) new_free(&(server_list[i].LastMessage));
        if (server_list[i].LastNotice) new_free(&(server_list[i].LastNotice));
        if (server_list[i].LastMessageSent) new_free(&(server_list[i].LastMessageSent));
        if (server_list[i].LastNoticeSent) new_free(&(server_list[i].LastNoticeSent));
        if (server_list[i].LastJoin) new_free(&(server_list[i].LastJoin));
        for (tmpnick = server_list[i].arlist; tmpnick;) {
            tmpnickfree = tmpnick;
            tmpnick = tmpnick->next;
            new_free(&(tmpnickfree->nick));
            new_free(&tmpnickfree);
        }
        for (tmpnick = server_list[i].nicklist; tmpnick;) {
            tmpnickfree = tmpnick;
            tmpnick=tmpnick->next;
            new_free(&(tmpnickfree->nick));
            new_free(&tmpnickfree);
        }
        for (tmpchan = server_list[i].ChanPendingList; tmpchan;) {
            tmpchanfree = tmpchan;
            tmpchan = tmpchan->next;
            new_free(&(tmpchanfree->channel));
            new_free(&(tmpchanfree->key));
            new_free(&(tmpchanfree->s_mode));
            new_free(&(tmpchanfree->topicstr));
            new_free(&tmpchanfree);
        }
/****************************************************************************/

	/* update all the structs with server in them */
	channel_server_delete(i);	/* fix `higher' servers */
	clear_channel_list(i);
	exec_server_delete(i);
	if (i < primary_server)
		--primary_server;
	if (i < from_server)
		--from_server;
	while ((tmp = traverse_all_windows(&flag)) != NULL)
		if (tmp->server > i)
			tmp->server--;

/**************************** Patched by Flier ******************************/
        /* only if we still have some servers left */
        if (i + 1 < number_of_servers)
/****************************************************************************/
 	bcopy((char *) &server_list[i + 1], (char *) &server_list[i], (number_of_servers - i - 1) * sizeof(Server));
/**************************** PATCHED by Flier *******************************/
	/*server_list = (Server *) new_realloc((char *) server_list, --number_of_servers * sizeof(Server));*/
        number_of_servers--;
        /* only if we still have some servers left */
        if (number_of_servers > 0)
            server_list = (Server *) new_realloc((char *) server_list, number_of_servers * sizeof(Server));
        else {
            new_free(&server_list);
            server_list = NULL;
        }
    Trace(SZ_TRACE_SERVER, "removed server");
    TraceServerInfo(2, 0);
/****************************************************************************/
}

/*
 * parse_server_info:  This parses a single string of the form
 * "server:portnum:password:nickname".  It the points port to the portnum
 * portion and password to the password portion.  This chews up the original
 * string, so * upon return, name will only point the the name.  If portnum
 * or password are missing or empty,  their respective returned value will
 * point to null.
 */
void
parse_server_info(char **name, char **port, char **password, char **nick, char **group)
{
	char *ptr, *ename, *savename = (char *) 0;

	*port = *password = *nick = *group = NULL;
	/* check for [i:p:v:6]:port style */
	if (**name == '[')
	{
		if ((ename = index((*name)+1, ']')))
		{
			*ename = '\0';
			savename = *name + 1;
			*name = ename + 1;	/* now points to empty or : we hope */
		}
 	}
	if ((ptr = (char *) index(*name, ':')) != NULL)
	{
		*(ptr++) = (char) 0;
		if (strlen(ptr) == 0)
			*port = (char *) 0;
		else
		{
			*port = ptr;
			if ((ptr = (char *) index(ptr, ':')) != NULL)
			{
				*(ptr++) = (char) 0;
				if (strlen(ptr) == 0)
					*password = '\0';
				else
				{
					*password = ptr;
					if ((ptr = (char *) index(ptr, ':'))
							!= NULL)
					{
						*(ptr++) = '\0';
						if (!strlen(ptr))
							*nick = NULL;
						else
						{
							*nick = ptr;
							if ((ptr = (char *) index(ptr,
									':')) != NULL)
							{
								*(ptr++) = '\0';
								if (!strlen(ptr))
									*group = NULL;
								else
									*group = ptr;
							}
						}
							
					}
				}
			}
		}
	}
	if (savename)
		*name = savename;
}

/**** WebSocket (IRCv3) input sanitisation ****
 * Server names must never contain control characters: a CR or LF
 * embedded in a name could be injected into the WebSocket request
 * line / Host: header (ws://, wss:// connections) or into any other
 * outbound protocol line.  Checked at parse time (/server, the
 * server list, IRCSERVER) so bad names can never get that far.
 **********************************************************************/
static int
server_name_has_ctrl(const char *name)
{
	const char *p;

	if (!name)
		return 0;
	for (p = name; *p; p++)
		if ((unsigned char) *p < 0x20 || (unsigned char) *p == 0x7f)
			return 1;
	return 0;
}

/*
 * ws_split_path: a ws:// or wss:// host may carry a request path
 * ("host/webirc/websocket/:443" or "host/path").  The path starts at the
 * first '/' and ends at the next ':' (the field separator) or at the end
 * of the string; it is cut out of host and copied to path (WS_MAX_PATH+1
 * bytes).  Returns 0 when there is no path, 1 when one was extracted and
 * -1 when it is not acceptable (too long or illegal characters).
 */
static int
ws_split_path(char *host, char *path)
{
	char	*start, *end;
	size_t	len;

	path[0] = '\0';
	if (!host || !(start = index(host, '/')))
		return 0;
	if (start == host)
		return -1;	/* no host name (or a unix socket path) */
	end = index(start, ':');
	len = end ? (size_t) (end - start) : strlen(start);
	if (len > WS_MAX_PATH)
		return -1;
	memcpy(path, start, len);
	path[len] = '\0';
	if (!ws_path_valid(path))
	{
		path[0] = '\0';
		return -1;
	}
	memmove(start, start + len, strlen(start + len) + 1);
	return 1;
}

/*
 * build_server_list: given a whitespace separated list of server names this
 * builds a list of those servers using add_to_server_list().  Since
 * add_to_server_list() is used to added each server specification, this can
 * be called many many times to add more servers to the server list.  Each
 * element in the server list case have one of the following forms:
 *
 * servername
 *
 * servername:port
 *
 * servername:port:password:nickname:group
 *
 * servername::password
 *
 * A host may also carry a WebSocket URI scheme (IRCv3 ws://, RFC 6455):
 *
 * ws://servername[/path][:port]
 *
 * where the optional /path is the HTTP request target of the upgrade
 * request (default "/"; some gateways need e.g. /webirc/websocket/).
 *
 * which is stored as a regular entry flagged as a WebSocket server
 * (enable_ws), using port 80 when no port is given.  wss:// works the
 * same way with the default port 443 and is additionally flagged as an
 * SSL server so the connection is upgraded to TLS.
 *
 * Note also that this routine mucks around with the server string passed to it,
 * so make sure this is ok .
 */
void
build_server_list(char *servers)
{
	char	*host,
		*rest,
		*password = (char *) 0,
		*port = (char *) 0,
		*nick = (char *) 0,
		*group = (char *) 0;
	int	port_num;

	if (servers == (char *) 0)
		return;
	while (servers)
	{
		if ((rest = (char *) index(servers, '\n')) != NULL)
			*rest++ = '\0';
		while ((host = next_arg(servers, &servers)) != NULL)
		{
/**** WebSocket (IRCv3 ws://) support ******************************
		 * Accept an optional ws:// or wss:// URI scheme on the host,
		 * remember the request, and fall back to the IRCv3 default
		 * ports (80/443) when no port is given.  wss:// entries are
		 * additionally flagged enable_ssl so login_to_server() upgrades
		 * the connection to TLS before the WebSocket handshake.
		 **************************************************************/
			int	is_ws = 0;
			char	listpath[WS_MAX_PATH + 1];
			int	default_port = irc_port;
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
			int	is_wss = 0;
#endif

			if (!strncasecmp(host, "ws://", 5))
			{
				host += 5;
				is_ws = 1;
				default_port = 80;
			}
			else if (!strncasecmp(host, "wss://", 6))
			{
				host += 6;
				is_ws = 1;
				default_port = 443;
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
				is_wss = 1;
#endif
			}
/****************************************************************************/
/**** reject control characters in the name
	 * (do not echo it back - that would re-inject the CR/LF) ****/
			if (server_name_has_ctrl(host))
			{
				say("SERVER: server list entry rejected (invalid characters)");
				continue;
			}
/****************************************************************************/
			listpath[0] = '\0';
			if (is_ws && ws_split_path(host, listpath) < 0)
			{
				say("SERVER: server list entry rejected (invalid WebSocket path)");
				continue;
			}
			parse_server_info(&host, &port, &password, &nick, &group);
			if (port && *port)
			{
				port_num = atoi(port);
				if (!port_num)
					port_num = default_port;
			}
			else
				port_num = default_port;
			add_to_server_list(host, port_num, password, nick, group, 0);
/**** WebSocket (IRCv3 ws://) support: flag the stored entry ****/
			if (is_ws && from_server >= 0 && from_server < number_of_servers)
			{
				server_list[from_server].enable_ws = 1;
				if (*listpath)
					malloc_strcpy(&server_list[from_server].ws_path, listpath);
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
				/* wss://: TLS upgrade before the WS handshake */
				if (is_wss)
					server_list[from_server].enable_ssl = 1;
#endif
			}
		}
		servers = rest;
	}
}

/*
 * connect_to_server_direct: handles the tcp connection to a server.  If
 * successful, the user is disconnected from any previously connected server,
 * the new server is added to the server list, and the user is registered on
 * the new server.  If connection to the server is not successful,  the
 * reason for failure is displayed and the previous server connection is
 * resumed uniterrupted.
 *
 * This version of connect_to_server() connects directly to a server
 */
static	int
connect_to_server_direct(char *server_name, int port, char *nick, char *group)
{
	int	new_des;
	int	use_ws;
	char	wspath[WS_MAX_PATH + 1];
#ifdef INET6
/*
	struct	sockaddr_storage	localaddr;
*/
/* For IPv4 only DCC */
	char	strlhost[1025];
	struct	addrinfo h, *r, *r0;
#else
	struct sockaddr_in localaddr;
	int	address_len;
#endif

	using_server_process = 0;
	oper_command = 0;
	errno = 0;
/**** WebSocket (IRCv3 ws://) support: consume the /server ws:// request;
	 * the actual handshake happens in login_to_server() once the
	 * (non-blocking) TCP connect completes. ****/
	use_ws = WSconnect;
	WSconnect = 0;
	snprintf(wspath, sizeof(wspath), "%s", WSpath);
	WSpath[0] = '\0';
/****************************************************************************/
#ifdef HAVE_SYS_UN_H
	if (*server_name == '/')
		new_des = connect_to_unix(port, server_name);
	else
#endif /* HAVE_SYS_UN_H */
/**************************** PATCHED by Flier ******************************/
		/*new_des = connect_by_number(port, server_name, 1);*/
        {
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                if (*server_name == '!') server_name++;
#endif
		new_des = connect_by_number(port, server_name, 1, 0);
        }
/****************************************************************************/
	if (new_des < 0)
	{
		char *e = NULL;
		switch (new_des)
		{
		default:
		case -2:
			e = "Unknown host";
			errno = 0;
			break;
		case -3:
			e = "socket";
			break;
		case -4:
			e = "connect";
			break;
		}

		say("Unable to connect to port %d of server %s: %s%s%s", port, server_name, e,
		    errno ? ": " : "", errno ? strerror(errno) : "");
		if (is_server_open(from_server))
			say("Connection to server %s resumed...", server_list[from_server].name);
		return (-1);
	}
#ifdef HAVE_SYS_UN_H
	if (*server_name != '/')
#endif /* HAVE_SYS_UN_H */
	{
#ifndef INET6
		address_len = sizeof(struct sockaddr_in);
		getsockname(new_des, (struct sockaddr *) &localaddr,
				&address_len);
#endif
	}
	update_all_status(0);
	add_to_server_list(server_name, port, (char *) 0, nick, group, 1);
	if (port)
	{
		server_list[from_server].read = new_des;
		server_list[from_server].write = new_des;
	}
	else
		server_list[from_server].read = new_des;
/**** WebSocket (IRCv3 ws://) support ******************************
		 * Mark the entry as a WebSocket server and bind a fresh
		 * WebSocket state to the new socket. Any stale state from a
		 * previous connection is freed first.
		 ************************************************************/
	if (use_ws)
	{
		server_list[from_server].ws_mode = 1;
		if (*wspath)
			malloc_strcpy(&server_list[from_server].ws_path, wspath);
	}
	if (server_list[from_server].ws_mode)
	{
		if (server_list[from_server].ws)
		{
			ws_free(server_list[from_server].ws);
			server_list[from_server].ws = (WebSocket *) 0;
		}
		server_list[from_server].ws = ws_new(new_des);
	}
/****************************************************************************/
#ifdef INET6
/* DCC works _only_ via IPv4, so we put IPv4 address here */
	gethostname(strlhost, sizeof(strlhost));
	memset(&h, 0, sizeof(h));
	h.ai_family = AF_INET;
	h.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(strlhost, "0", &h, &r0) == 0)
	{
		struct sockaddr_in tmps;
		for (r = r0; r; r = r->ai_next) {
			memcpy(&tmps, r->ai_addr, r->ai_addrlen);
			server_list[from_server].local_addr.s_addr = tmps.sin_addr.s_addr;
			freeaddrinfo(r0);
			break;
		}
	}
#else
	server_list[from_server].local_addr.s_addr = localaddr.sin_addr.s_addr;
#endif
	server_list[from_server].operator = 0;
	return (0);
}

/*
 * connect_to_server_process: handles the tcp connection to a server.  If
 * successful, the user is disconnected from any previously connected server,
 * the new server is added to the server list, and the user is registered on
 * the new server.  If connection to the server is not successful,  the
 * reason for failure is displayed and the previous server connection is
 * resumed uniterrupted.
 *
 * This version of connect_to_server() uses the ircio process to talk to a
 * server
 */
static	int
connect_to_server_process(char *server_name, int port, char *nick, char *group)
{
	int	write_des[2],
		read_des[2],
		pid,
		c;
	char	*path,
		*name = (char *) 0,
		*s;
	char	buffer[BIG_BUFFER_SIZE+1];
	int	old_timeout;

	path = IRCIO_PATH;
	if ((s = rindex(path, '/')) != NULL)
		malloc_strcpy(&name, s + 1);
	if (!name)
		name = path;
	if (*path == '\0')
		return (connect_to_server_direct(server_name, port, nick, group));
	using_server_process = 1;
	oper_command = 0;
	write_des[0] = -1;
	write_des[1] = -1;
	/* PATCHED (static analysis): pre-initialise the second
	 * pipe's fds so the failure cleanup below can never close junk. */
	read_des[0] = -1;
	read_des[1] = -1;
	if (pipe(write_des) || pipe(read_des))
	{
		if (write_des[0] != -1)
		{
			new_close(write_des[0]);
			new_close(write_des[1]);
		}
		/* PATCHED (static analysis): close the partially
		 * created read pipe too (fd leak). */
		if (read_des[0] != -1)
		{
			new_close(read_des[0]);
			new_close(read_des[1]);
		}
		say("Couldn't start new process: %s", strerror(errno));
		return (connect_to_server_direct(server_name, port, nick, group));
	}
	switch (pid = fork())
	{
	case -1:
		say("Couldn't start new process: %s\n", strerror(errno));
		/* PATCHED (static analysis): don't leak the four
		 * pipe fds when fork() fails. */
		new_close(read_des[0]);
		new_close(read_des[1]);
		new_close(write_des[0]);
		new_close(write_des[1]);
		return (-1);
	case 0:
		(void) MY_SIGNAL(SIGINT, (sigfunc *)SIG_IGN, 0);
		dup2(read_des[1], 1);
		dup2(write_des[0], 0);
		new_close(read_des[0]);
		new_close(read_des[1]);
		new_close(write_des[0]);
		new_close(write_des[1]);
		snprintf(buffer, sizeof buffer, "%u", port);
		setuid(getuid());
		execl(path, name, server_name, buffer, (char *) 0);
		printf("-5 0\n"); /* -1 - -4 returned by connect_by_number() */
		fflush(stdout);
		_exit(1);
	default:
		new_close(read_des[1]);
		new_close(write_des[0]);
		break;
	}
	old_timeout = dgets_timeout(3);
	c = dgets(buffer, BIG_BUFFER_SIZE, read_des[0], (char *) 0);
	(void) dgets_timeout(old_timeout);
	if ((c == 0) || ((c = atoi(buffer)) != 0))
	{
		if (c == -5)
		{
			/* PATCHED (static analysis): close the pipe fds
			 * before handing over to the direct connector (fd leak). */
			new_close(read_des[0]);
			new_close(write_des[1]);
			return (connect_to_server_direct(server_name, port, nick, group));
		}
		else
		{
			char *ptr;

			if ((ptr = (char *) index(buffer, ' ')) != NULL)
			{
				ptr++;
				if (atoi(ptr) > 0)
		say("Unable to connect to port %d of server %s: %s",
			port, server_name, strerror(atoi(ptr)));
				else
		say("Unable to connect to port %d of server %s: Unknown host",
							port, server_name);
			}
			else
		say("Unable to connect to port %d of server %s: Unknown host",
							port, server_name);
			if (is_server_open(from_server))
				say("Connection to server %s resumed...",
						server_list[from_server].name);
			new_close(read_des[0]);
			new_close(write_des[1]);
			return (-1);
		}
	}
	update_all_status(0);
	add_to_server_list(server_name, port, (char *) 0, nick, group, 1);
	server_list[from_server].read = read_des[0];
	server_list[from_server].write = write_des[1];
	server_list[from_server].pid = pid;
	server_list[from_server].operator = 0;
	return (0);
}

/*
 * connect_to_server: Given a name and portnumber, this will attempt to
 * connect to that server using either a direct connection or process
 * connection, depending on the value of using_server_process.  If connection
 * is successful, the proper NICK, USER, and PASS commands are sent to the
 * server.  If the c_server parameter is not -1, then the server with that
 * index will be closed upon successful connection here. Also, if connection
 * is successful, the attempting_to_connect variable is incremented.  This is
 * checked in the notice.c routines to make sure that connection was truely
 * successful (and not closed immediately by the server).
 */
int
connect_to_server(char *server_name, int port, char *nick, char *group, int c_server)
{
	int	server_index;
#ifdef INET6
	struct	sockaddr_storage	sa;
	int salen = sizeof( struct sockaddr_storage );
        char    srvname[mybufsize / 4];
#else
	struct sockaddr_in	sa;
	int salen = sizeof( struct sockaddr_in );
#endif
/**************************** PATCHED by Flier ******************************/
        int i;

        LastServer = time(NULL);
/****************************************************************************/
 	save_message_from();
	message_from((char *) 0, LOG_CURRENT);
#ifdef INET6
        if (server_name && (*server_name == '[')) {
            char *ename;

            if ((ename = index(server_name, ']'))) {
                server_name++;
                *ename = '\0';
                strmcpy(srvname, server_name, sizeof(srvname));
                server_name = srvname; /* server name without [] */
            }
        }
#endif
	server_index = find_in_server_list(server_name, port, nick);
/**************************** PATCHED by Flier ******************************/
        /* Fix for ircII bug where client believes it is connected to
         * two servers if following sequence is executed:
         * 1) connect to server
         * 2) /s server which is firewalled or timeouts
         * 3) /s new_server while 2) is still in progress
         * Now client is confused about servers. */
        for (i = 0; i < number_of_servers; i++) {
            if ((server_list[i].flags) & CLEAR_PENDING) {
                Trace(SZ_TRACE_CONNECT, "clear channels on server %d", i);
                clear_channel_list(i);
            }
            if ((server_list[i].flags) & CLOSE_PENDING) {
		server_list[i].close_serv = -1;
		server_list[i].flags &= ~(CLOSE_PENDING | CLEAR_PENDING);
                close_server(i, "broken connect");
            }
        }
/****************************************************************************/
/**** WebSocket (IRCv3 ws://) support ****/
        int ws_requested;
/****************************************************************************/
	attempting_to_connect = 1;
	/*
	 * check if the server doesn't exist, or that we're not already
	 * connected to it.
         */
	if (!is_server_connected(server_index))
	{
		if (is_server_open(server_index))
			close_server(server_index, empty_string);
		if (port == -1)
		{
			if (server_index != -1)
				port = server_list[server_index].port;
			else
				port = irc_port;
		}
		say("Connecting to port %d of server %s", port, server_name);

		if (!qflag)
			load_ircquick();

/**************************** PATCHED by Flier ******************************/
                Trace(SZ_TRACE_CONNECT, "connecting to %s:%d",
                      FormatServerName(server_name), port);
                TraceServerInfo(2, 1);
                /* transfer auto-reply and tabkey lists */
                if (CheckServer(c_server) && server_index >= 0 && server_index != c_server) {
                    struct nicks *tmp;
                    struct nicks *tmpfree;

                    if (server_list[server_index].LastMessage)
                        new_free(&(server_list[server_index].LastMessage));
                    if (server_list[server_index].LastNotice)
                        new_free(&(server_list[server_index].LastNotice));
                    if (server_list[server_index].LastMessageSent)
                        new_free(&(server_list[server_index].LastMessageSent));
                    if (server_list[server_index].LastNoticeSent)
                        new_free(&(server_list[server_index].LastNoticeSent));
                    if (server_list[c_server].LastMessage)
                        malloc_strcpy(&(server_list[server_index].LastMessage),
                                      server_list[c_server].LastMessage);
                    if (server_list[c_server].LastNotice)
                        malloc_strcpy(&(server_list[server_index].LastNotice),
                                      server_list[c_server].LastNotice);
                    if (server_list[c_server].LastMessageSent)
                        malloc_strcpy(&(server_list[server_index].LastMessageSent),
                                      server_list[c_server].LastMessageSent);
                    if (server_list[c_server].LastNoticeSent)
                        malloc_strcpy(&(server_list[server_index].LastNoticeSent),
                                      server_list[c_server].LastNoticeSent);
                    for (tmp = server_list[server_index].arlist; tmp;) {
                        tmpfree = tmp;
                        tmp = tmp->next;
                        new_free(&(tmpfree->nick));
                        new_free(&tmpfree);
                    }
                    server_list[server_index].arcur = server_list[c_server].arcur;
                    server_list[server_index].arlist = server_list[c_server].arlist;
                    server_list[c_server].arcur = NULL;
                    server_list[c_server].arlist = NULL;
                    for (tmp = server_list[server_index].nicklist; tmp;) {
                        tmpfree = tmp;
                        tmp = tmp->next;
                        new_free(&(tmpfree->nick));
                        new_free(&tmpfree);
                    }
                    server_list[server_index].nickcur = server_list[c_server].nickcur;
                    server_list[server_index].nicklist = server_list[c_server].nicklist;
                    server_list[c_server].nickcur = NULL;
                    server_list[c_server].nicklist = NULL;
                }
/****************************************************************************/
/**** WebSocket (IRCv3 ws://) support ******************************
	 * A stored WebSocket server is re-connected over WebSocket;
	 * remember the request because connect_to_server_direct()
	 * consumes WSconnect.  WebSocket requires direct mode.
	 **************************************************************/
		if (server_index != -1 && server_list[server_index].enable_ws)
			WSconnect = 1;
		ws_requested = WSconnect;
		if (using_server_process && !WSconnect)
			server_index = connect_to_server_process(server_name, port, nick, group);
		else
			server_index = connect_to_server_direct(server_name, port, nick, group);
/****************************************************************************/
		if (server_index)
		{
			attempting_to_connect = 0;
 			restore_message_from();
/**************************** Patched by Flier ******************************/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                        SSLconnect = 0;
                        WSSconnect = 0;
#endif
/****************************************************************************/
			return -1;
		}
/**** WebSocket (IRCv3 ws://) support: persist the flag so later
	 * re-connects (/server <name|number>, window switching,
	 * AUTO_RECONNECT) reuse the WebSocket transport. ****/
		if (ws_requested && from_server >= 0)
			server_list[from_server].enable_ws = 1;
/****************************************************************************/
		if ((c_server != -1) && (c_server != from_server))
		{
#ifdef NON_BLOCKING_CONNECTS
#if defined(GKM)
			say("--- server %s will be closed when we connect", server_list[c_server].name);
			if (server_list[c_server].flags & CLOSE_PENDING)
				say("--- why are we flagging this for closing a second time?");
#endif
/**************************** PATCHED by Flier ******************************/
                        say("Server %s:%d will be closed when we connect",
                            get_server_name(c_server),
                            server_list[c_server].port);
/****************************************************************************/
			server_list[from_server].close_serv = c_server;
			server_list[c_server].flags |= CLOSE_PENDING;
			server_list[c_server].connected = 0;
#else
			close_server(c_server, empty_string);
#endif /* NON_BLOCKING_CONNECTS */
		}
		else
		{
			server_list[from_server].close_serv = -1;
		}
/**************************** Patched by Flier ******************************/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                if (SSLconnect || WSSconnect || *server_name == '!' || server_list[from_server].enable_ssl) {
                    server_list[from_server].enable_ssl = 1;
                    server_list[from_server].flags |= SSL_CONNECT;
                }
                SSLconnect = 0;
                WSSconnect = 0;
#endif
/****************************************************************************/
		if (connect_next_nick)
		{
			if (*connect_next_nick)
				malloc_strcpy(&(server_list[from_server].nickname), connect_next_nick);
			new_free(&connect_next_nick);
		}
		if (connect_next_password)
		{
			if (*connect_next_password)
				malloc_strcpy(&(server_list[from_server].password),
					connect_next_password);
			new_free(&connect_next_password);
		}
		if (server_list[from_server].nickname == (char *) 0)
			malloc_strcpy(&(server_list[from_server].nickname),
					nickname);
		server_list[from_server].flags &= ~LOGGED_IN;
		/*
		 * this used to be an ifndef NON_BLOCKING_CONNECTS .. we want to do this
		 * whenever the connection is valid, it's possible for a connect to be
		 * "immediate".
		 */
		if (is_server_open(from_server) &&
			getpeername(server_list[from_server].read, (struct sockaddr *) &sa, &salen) != -1)
			login_to_server(from_server);
	}
	else
	{
		if (port == -1)
		{
			if (server_index != -1)
				port = server_list[server_index].port;
			else
				port = irc_port;
		}
		say("Connected to port %d of server %s", port, server_name);
		from_server = server_index;
		if ((c_server != -1) && (c_server != from_server))
			close_server(c_server, empty_string);
	}
	update_all_status(0);
 	restore_message_from();
	return 0;
}

#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
/*
 * Copy a certificate name field to dst for display, replacing control
 * characters: the value comes from the (possibly hostile) peer and is
 * printed on the user's terminal.
 */
static void
cert_name_for_display(char *dst, size_t dstsize, const char *src, size_t srclen)
{
    size_t i;

    if (srclen > dstsize - 1)
        srclen = dstsize - 1;
    for (i = 0; i < srclen; i++)
        dst[i] = ((unsigned char) src[i] < 0x20 || (unsigned char) src[i] == 0x7f)
                 ? '?' : src[i];
    dst[srclen] = '\0';
}
#endif

#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
/*
 * Server Name Indication: virtual-hosting TLS front ends (and most
 * WebSocket gateways) pick the certificate by SNI, so without it the
 * name check against the presented certificate fails.  IP literals are
 * not valid SNI host names (RFC 6066).
 */
static int
tls_name_is_dns(const char *name)
{
	struct in_addr v4;
	struct in6_addr v6;

	return name && *name && *name != '/' &&
	       inet_pton(AF_INET, name, &v4) != 1 &&
	       inet_pton(AF_INET6, name, &v6) != 1;
}
#endif

/*
 * Show the certificate chain presented by the server: for each
 * certificate its subject, issuer, validity period and SHA-256
 * fingerprint, so the user can see exactly which certificate was
 * used (e.g. when a self signed certificate makes the connection
 * fail).  Used when connecting and by /SZINFO.  All strings come from
 * the peer and are sanitized before being displayed.
 */
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
static void
say_cert_details(int depth, const char *subject, const char *issuer,
                 const char *from, const char *to, const char *fingerprint)
{
    say("SSL: certificate %d subject: %s", depth, subject);
    say("SSL: certificate %d issuer:  %s", depth, issuer);
    say("SSL: certificate %d valid from %s to %s", depth, from, to);
    say("SSL: certificate %d SHA-256:  %s", depth, fingerprint);
}

/* Append "kind:name" to a comma separated list, ending it with "..."
 * when the buffer is full. */
static void
cert_names_append(char *dst, size_t dstsize, const char *kind, const char *name)
{
    size_t len = strlen(dst), need = strlen(kind) + strlen(name) + (len ? 2 : 0);

    if (len + need + 6 > dstsize) {
        if (len < 3 || strcmp(dst + len - 3, "..."))
            snprintf(dst + len, dstsize - len, "%s...", len ? ", " : "");
        return;
    }
    snprintf(dst + len, dstsize - len, "%s%s%s", len ? ", " : "", kind, name);
}

/* What the server certificate (index 0) says about the name we asked
 * for: its subjectAltName list, whether it covers that name, and
 * whether SNI was sent.  A certificate whose subject differs from the
 * server name is trusted when the name is in this list. */
static void
say_cert_names(const char *names, int covers, const char *servername,
               const char *sni)
{
    say("SSL: certificate 0 alternative names: %s",
        names[0] ? names : "(none, common name is used)");
    say("SSL: requested name %s is %s by certificate 0 (SNI %s)", servername,
        covers ? "covered" : "NOT covered", sni ? "sent" : "not sent");
}

static void
cert_fingerprint_for_display(const unsigned char *md, size_t len,
                             char *dst, size_t dstsize)
{
    size_t i, pos = 0;

    dst[0] = '\0';
    for (i = 0; i < len && pos + 4 <= dstsize; i++)
        pos += snprintf(dst + pos, dstsize - pos, i ? ":%02X" : "%02X", md[i]);
}
#endif

#if defined(HAVE_SSL)
static void
cert_time_for_display(time_t t, char *dst, size_t dstsize)
{
    struct tm tmbuf;

    if (t == (time_t) -1 || gmtime_r(&t, &tmbuf) == NULL ||
        strftime(dst, dstsize, "%Y-%m-%d %H:%M:%S UTC", &tmbuf) == 0)
        snprintf(dst, dstsize, "?");
}

static void
say_peer_cert_chain(gnutls_session_t session, const char *servername)
{
    const gnutls_datum_t *certlist;
    unsigned int numcerts, i;

    if (gnutls_certificate_type_get(session) != GNUTLS_CRT_X509)
        return;
    certlist = gnutls_certificate_get_peers(session, &numcerts);
    if (certlist == NULL || numcerts == 0)
    {
        say("SSL: no server certificate available");
        return;
    }
    for (i = 0; i < numcerts; i++)
    {
        gnutls_x509_crt_t cert;
        char dn[512], idn[512], subject[512], issuer[512];
        char from[40], to[40], fphex[128];
        unsigned char fp[32];
        size_t dnsize = sizeof(dn), idnsize = sizeof(idn), fpsize = sizeof(fp);

        if (gnutls_x509_crt_init(&cert) < 0)
            continue;
        if (gnutls_x509_crt_import(cert, &certlist[i], GNUTLS_X509_FMT_DER) < 0)
        {
            say("SSL: certificate %u cannot be parsed", i);
            gnutls_x509_crt_deinit(cert);
            continue;
        }
        if (gnutls_x509_crt_get_dn(cert, dn, &dnsize) != 0)
            strcpy(dn, "?");
        if (gnutls_x509_crt_get_issuer_dn(cert, idn, &idnsize) != 0)
            strcpy(idn, "?");
        cert_name_for_display(subject, sizeof(subject), dn, strlen(dn));
        cert_name_for_display(issuer, sizeof(issuer), idn, strlen(idn));
        cert_time_for_display(gnutls_x509_crt_get_activation_time(cert),
                              from, sizeof(from));
        cert_time_for_display(gnutls_x509_crt_get_expiration_time(cert),
                              to, sizeof(to));
        if (gnutls_x509_crt_get_fingerprint(cert, GNUTLS_DIG_SHA256, fp,
                                            &fpsize) == 0)
            cert_fingerprint_for_display(fp, fpsize, fphex, sizeof(fphex));
        else
            strcpy(fphex, "?");
        say_cert_details((int) i, subject, issuer, from, to, fphex);
        if (i == 0) {
            char names[1024], name[256];
            int seq, type;

            names[0] = '\0';
            for (seq = 0; seq < 64; seq++) {
                size_t namesize = sizeof(name) - 1;
                char shown[256];

                type = gnutls_x509_crt_get_subject_alt_name(cert, seq, name,
                                                            &namesize, NULL);
                if (type == GNUTLS_E_SHORT_MEMORY_BUFFER)
                    continue;
                if (type < 0)
                    break;
                if (type == GNUTLS_SAN_DNSNAME) {
                    name[namesize] = '\0';
                    cert_name_for_display(shown, sizeof(shown), name,
                                          strlen(name));
                    cert_names_append(names, sizeof(names), "DNS:", shown);
                } else if (type == GNUTLS_SAN_IPADDRESS &&
                           (namesize == 4 || namesize == 16)) {
                    char ip[INET6_ADDRSTRLEN];

                    if (inet_ntop(namesize == 4 ? AF_INET : AF_INET6, name,
                                  ip, sizeof(ip)))
                        cert_names_append(names, sizeof(names), "IP:", ip);
                }
            }
            say_cert_names(names,
                           gnutls_x509_crt_check_hostname(cert, servername) != 0,
                           servername,
                           tls_name_is_dns(servername) ? servername : NULL);
        }
        gnutls_x509_crt_deinit(cert);
    }
}
#elif defined(HAVE_OPENSSL)
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
static void
cert_name_x509_for_display(const X509_NAME *name, char *dst, size_t dstsize)
#else
static void
cert_name_x509_for_display(X509_NAME *name, char *dst, size_t dstsize)
#endif
{
    char buf[512];

    if (name && X509_NAME_oneline(name, buf, sizeof(buf)))
        cert_name_for_display(dst, dstsize, buf, strlen(buf));
    else
        snprintf(dst, dstsize, "?");
}

static void
cert_time_for_display(const ASN1_TIME *t, char *dst, size_t dstsize)
{
    BIO *bio = BIO_new(BIO_s_mem());
    int n = 0;

    if (bio && t && ASN1_TIME_print(bio, (ASN1_TIME *) t) > 0)
        n = BIO_read(bio, dst, (int) dstsize - 1);
    if (n > 0)
        dst[n] = '\0';
    else
        snprintf(dst, dstsize, "?");
    if (bio)
        BIO_free(bio);
}

static int peer_cert_matches_name(X509 *cert, const char *name);

static void
say_peer_cert_chain(SSL *ssl, const char *servername)
{
    STACK_OF(X509) *chain = SSL_get_peer_cert_chain(ssl);
    int i, numcerts = chain ? sk_X509_num(chain) : 0;
    long result = SSL_get_verify_result(ssl);

    if (numcerts == 0)
        say("SSL: no server certificate available");
    for (i = 0; i < numcerts; i++)
    {
        X509 *cert = sk_X509_value(chain, i);
        char subject[512], issuer[512], from[64], to[64], fphex[128];
        unsigned char md[EVP_MAX_MD_SIZE];
        unsigned int mdlen = 0;

        cert_name_x509_for_display(X509_get_subject_name(cert),
                                   subject, sizeof(subject));
        cert_name_x509_for_display(X509_get_issuer_name(cert),
                                   issuer, sizeof(issuer));
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
        cert_time_for_display(X509_get0_notBefore(cert), from, sizeof(from));
        cert_time_for_display(X509_get0_notAfter(cert), to, sizeof(to));
#else
        cert_time_for_display(X509_get_notBefore(cert), from, sizeof(from));
        cert_time_for_display(X509_get_notAfter(cert), to, sizeof(to));
#endif
        if (X509_digest(cert, EVP_sha256(), md, &mdlen))
            cert_fingerprint_for_display(md, mdlen, fphex, sizeof(fphex));
        else
            strcpy(fphex, "?");
        say_cert_details(i, subject, issuer, from, to, fphex);
        if (i == 0) {
            char names[1024];
            GENERAL_NAMES *gens = X509_get_ext_d2i(cert, NID_subject_alt_name,
                                                   NULL, NULL);
            int j, numnames = gens ? sk_GENERAL_NAME_num(gens) : 0;

            names[0] = '\0';
            for (j = 0; j < numnames; j++) {
                const GENERAL_NAME *gen = sk_GENERAL_NAME_value(gens, j);

                if (gen->type == GEN_DNS) {
                    char shown[256];
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
                    const char *data = (const char *) ASN1_STRING_get0_data(gen->d.dNSName);
#else
                    const char *data = (const char *) ASN1_STRING_data(gen->d.dNSName);
#endif
                    cert_name_for_display(shown, sizeof(shown), data,
                                          (size_t) ASN1_STRING_length(gen->d.dNSName));
                    cert_names_append(names, sizeof(names), "DNS:", shown);
                } else if (gen->type == GEN_IPADD) {
                    char ip[INET6_ADDRSTRLEN];
                    int iplen = ASN1_STRING_length(gen->d.iPAddress);
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
                    const unsigned char *ipdata = ASN1_STRING_get0_data(gen->d.iPAddress);
#else
                    const unsigned char *ipdata = ASN1_STRING_data(gen->d.iPAddress);
#endif

                    if ((iplen == 4 || iplen == 16) &&
                        inet_ntop(iplen == 4 ? AF_INET : AF_INET6, ipdata,
                                  ip, sizeof(ip)))
                        cert_names_append(names, sizeof(names), "IP:", ip);
                }
            }
            if (gens)
                GENERAL_NAMES_free(gens);
            say_cert_names(names, peer_cert_matches_name(cert, servername),
                           servername,
                           tls_name_is_dns(servername) ? servername : NULL);
        }
    }
    say("SSL: certificate verification: %s",
        X509_verify_cert_error_string(result));
}
#endif

/* Verify certificate validity with GnuTLS, return non-zero if not valid */
#if defined(HAVE_SSL)
#define SZCERTCHK(status, flag, string) \
        if (status & flag) { \
            if (!get_int_var(SSL_VERIFY_CERTIFICATE_VAR)) \
                say("Certificate for %s is not valid: %s", servername, string); \
            if (errorstr && *errorstr) malloc_strcat(errorstr, ", "); \
            malloc_strcat(errorstr, string); \
        }
int CheckCertValidityGnuTLS(char *servername, int certstatus, gnutls_session_t session, char **errorstr)
{
    SZCERTCHK(certstatus, GNUTLS_CERT_INVALID, "certificate is not trusted")
    SZCERTCHK(certstatus, GNUTLS_CERT_REVOKED, "certificate has been revoked")
    SZCERTCHK(certstatus, GNUTLS_CERT_SIGNER_NOT_FOUND, "certificate's issuer is not known")
    SZCERTCHK(certstatus, GNUTLS_CERT_SIGNER_NOT_CA, "certificate is not signed by a CA certificate")
    SZCERTCHK(certstatus, GNUTLS_CERT_INSECURE_ALGORITHM, "certificate uses insecure algorithm")
    SZCERTCHK(certstatus, GNUTLS_CERT_NOT_ACTIVATED, "certificate is not yet active")
    SZCERTCHK(certstatus, GNUTLS_CERT_EXPIRED, "certificate has expired")

    if (gnutls_certificate_type_get(session) == GNUTLS_CRT_X509) {
        int err;
        gnutls_x509_crt_t cert;
        const gnutls_datum_t *certlist;
        unsigned int numcerts;

        /* a certificate that cannot be examined cannot be matched
         * against the server name: fail closed */
        if ((err = gnutls_x509_crt_init(&cert)) < 0) {
            say("Error initializing certificate: %s", gnutls_strerror(err));
            SZCERTCHK(1, 1, "cannot examine the server certificate")
            return(1);
        }
        if ((certlist = gnutls_certificate_get_peers(session, &numcerts)) == NULL) {
            say("Certificate not found");
            gnutls_x509_crt_deinit(cert);
            SZCERTCHK(1, 1, "no server certificate")
            return(1);
        }
        if ((err = gnutls_x509_crt_import(cert, certlist, GNUTLS_X509_FMT_DER)) < 0) {
            say("Error parsing certificate: %s", gnutls_strerror(err));
            gnutls_x509_crt_deinit(cert);
            SZCERTCHK(1, 1, "cannot parse the server certificate")
            return(1);
        }
        if (!gnutls_x509_crt_check_hostname(cert, servername)) {
            char tmpbuf[mybufsize];
            char dn[mybufsize];
            size_t dnsize = sizeof(dn);
            char *cnstr = NULL;

            /* report the SUBJECT DN (was: the issuer DN, which
             * is normally the CA and can never match the server name).
             * The CN is display aid only; matching itself is done by
             * gnutls_x509_crt_check_hostname(), which is SAN-aware. */
            if (gnutls_x509_crt_get_dn(cert, dn, &dnsize) == 0) {
                cnstr = strstr(dn, "CN=");
                if (cnstr) {
                    cnstr += 3;
                    /* cut at the next RDN separator */
                    {
                        char *comma = strchr(cnstr, ',');
                        if (comma)
                            *comma = '\0';
                    }
                }
            }
            if (cnstr && *cnstr) {
                char shown[256];

                cert_name_for_display(shown, sizeof(shown), cnstr, strlen(cnstr));
                snprintf(tmpbuf, sizeof(tmpbuf), "common name %s does not match", shown);
            }
            else
                strncpy(tmpbuf, "certificate name does not match", sizeof(tmpbuf));

            err = 1;
            SZCERTCHK(err, err, tmpbuf);
            gnutls_x509_crt_deinit(cert);
            return(1);
        }
        gnutls_x509_crt_deinit(cert);
    }

    if (certstatus != 0)
        return(1);

    return(0);
}
#endif

/* Verify certificate validity with OpenSSL, return non-zero if not valid */
#if defined(HAVE_OPENSSL)
/* OpenSSL reports a single X509_V_ERR_* code from
 * SSL_get_verify_result() (unlike GnuTLS, whose certstatus is a
 * bit-flag set), so equality is the correct test here - a bitwise
 * '&' would produce false positives on these codes.  Codes not
 * listed below therefore slip past the friendly messages, but the
 * trailing certstatus != X509_V_OK check still fails closed and
 * appends OpenSSL's own error string as a fallback, so the caller's
 * rejection message is never just "N/A".  (Message quality only -
 * the verdict was already fail closed.) */
#define SZCERTCHK(status, flag, string) \
        if (status == flag) { \
            if (!get_int_var(SSL_VERIFY_CERTIFICATE_VAR)) \
                say("Certificate for %s is not valid: %s", servername, string); \
            if (errorstr && *errorstr) malloc_strcat(errorstr, ", "); \
            malloc_strcat(errorstr, string); \
        }
/* RFC 6125-style peer certificate name matching.
 *
 * IP literals are matched against the certificate's iPAddress SAN
 * entries (X509_check_ip()); hostnames are matched against the
 * dNSName SAN entries with X509_check_host(), which falls back to the
 * subject CN only when the certificate carries no dNSName SANs.  The
 * NO_PARTIAL_WILDCARDS flag keeps wildcard matching RFC 6125-strict:
 * "*.example.com" matches "foo.example.com" but neither "example.com"
 * itself nor "foo.bar.example.com".
 *
 * wild_match() must never be used here: it is ScrollZ's pattern and
 * regex matcher, so a certificate CN of "*" would match every server
 * and metacharacters in a peer-controlled CN would steer the match
 *).  Returns 0 (fail closed) for a missing
 * certificate, a missing name, or any name the certificate does not
 * cover.
 */
static int
peer_cert_matches_name(X509 *cert, const char *name)
{
    struct in_addr v4;
    struct in6_addr v6;

#if defined(X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS)
    const int flags = X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS;
#else
    const int flags = 0;
#endif

    if (!cert || !name || !*name)
        return 0;

    if (inet_pton(AF_INET, name, &v4) == 1)
        return X509_check_ip(cert, (const unsigned char *) &v4,
                             sizeof(v4), 0) == 1;
    if (inet_pton(AF_INET6, name, &v6) == 1)
        return X509_check_ip(cert, (const unsigned char *) &v6,
                             sizeof(v6), 0) == 1;
    return X509_check_host(cert, name, strlen(name), flags, NULL) == 1;
}

int CheckCertValidityOpenSSL(char *servername, int certstatus, X509 *cert, char **errorstr)
{
    SZCERTCHK(certstatus, X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY, "certificate's issuer is not known")
    SZCERTCHK(certstatus, X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN, "self signed certificate encountered")
    SZCERTCHK(certstatus, X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT, "self signed certificate encountered")
    SZCERTCHK(certstatus, X509_V_ERR_CERT_NOT_YET_VALID, "certificate is not yet active")
    SZCERTCHK(certstatus, X509_V_ERR_CERT_HAS_EXPIRED, "certificate has expired")

    if (cert && !peer_cert_matches_name(cert, servername)) {
        char tmpbuf[mybufsize];
        char cn[256];
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
        const X509_NAME *xname;
#else
        X509_NAME *xname;
#endif
        int idx = -1;

        cn[0] = '\0';
        xname = X509_get_subject_name(cert);
        /* Display aid only - never use the CN for matching (see
         * peer_cert_matches_name() above).  Guard the extraction
         * against failure and truncation. */
        if (xname)
            idx = X509_NAME_get_index_by_NID(xname, NID_commonName, -1);
        if (idx >= 0) {
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
            const X509_NAME_ENTRY *ent = X509_NAME_get_entry(xname, idx);
            const ASN1_STRING *as = ent ? X509_NAME_ENTRY_get_data(ent) : NULL;
#else
            X509_NAME_ENTRY *ent = X509_NAME_get_entry(xname, idx);
            ASN1_STRING *as = ent ? X509_NAME_ENTRY_get_data(ent) : NULL;
#endif

            if (as)
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
                cert_name_for_display(cn, sizeof(cn),
                                      (const char *) ASN1_STRING_get0_data(as),
                                      (size_t) ASN1_STRING_length(as));
#else
                cert_name_for_display(cn, sizeof(cn),
                                      (const char *) ASN1_STRING_data(as),
                                      (size_t) ASN1_STRING_length(as));
#endif
        }
        if (cn[0]) {
            snprintf(tmpbuf, sizeof(tmpbuf),
                     "common name %s does not match", cn);
        } else {
            strncpy(tmpbuf, "certificate name does not match",
                    sizeof(tmpbuf));
        }
        SZCERTCHK(1, 1, tmpbuf);
        return(1);
    }

    if (certstatus != X509_V_OK) {
        /* fail closed for every non-OK code, including
         * combined/unlisted ones (the SZCERTCHK rows above only
         * cover the common single codes).  Give the user something
         * specific instead of the generic "N/A" when verification
         * is ON, and a warning when it is OFF - matching what the
         * listed codes above do.  Message quality only: the verdict
         * (return 1 = not valid) is unchanged; the caller still
         * decides whether to disconnect based on
         * SSL_VERIFY_CERTIFICATE. */
        if (errorstr && !*errorstr) {
            if (!get_int_var(SSL_VERIFY_CERTIFICATE_VAR))
                say("Certificate for %s is not valid: %s",
                    servername,
                    X509_verify_cert_error_string(certstatus));
            malloc_strcat(errorstr,
                          (char *) X509_verify_cert_error_string(certstatus));
        }
        return(1);
    }

    return(0);
}
#endif

/**** WebSocket (IRCv3 wss://) support ******************************
	 * login_to_server() upgrades the socket to TLS before the
	 * WebSocket handshake; from then on websocket.c must never
	 * read()/write() the fd directly.  Attach the session's
	 * read/write/pending adapters to the WebSocket so all of its
	 * I/O (handshake included) goes through the TLS layer.
	 **************************************************************/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
#if defined(HAVE_SSL)
/*
 * GnuTLS signals retry conditions (a partial/short TLS record, or a
 * signal during I/O) with negative error codes and never touches errno,
 * so websocket.c's errno == EINTR retry logic never sees them and would
 * tear the connection down on the first GNUTLS_E_AGAIN -- which TLS 1.3
 * returns routinely right after the handshake, before any application
 * data has been buffered.  Map the retryable codes onto the EINTR
 * convention the WebSocket core already speaks (this mirrors the
 * classic-path fix in SSL_dgets(), commit 1cb2882).  On the blocking
 * session fd the retried gnutls_record_recv()/gnutls_record_send() wait
 * for the peer instead of spinning, so an immediate retry is safe
 * (verified: gnutls_record_recv blocks in read() between AGAIN results,
 * it does not hot-loop).  Other negative codes -- including
 * GNUTLS_E_WARNING_ALERT_RECEIVED, which can carry a close_notify
 * shutdown signal -- stay fatal, as before.
 */
static ssize_t
ws_gnutls_read(void *handle, void *buf, size_t len)
{
    ssize_t n = gnutls_record_recv((gnutls_session_t) handle, buf, len);

    if (n == GNUTLS_E_AGAIN || n == GNUTLS_E_INTERRUPTED) {
        errno = EINTR;
        return -1;
    }
    return n;
}

static ssize_t
ws_gnutls_write(void *handle, const void *buf, size_t len)
{
    ssize_t n = gnutls_record_send((gnutls_session_t) handle, buf, len);

    if (n == GNUTLS_E_AGAIN || n == GNUTLS_E_INTERRUPTED) {
        errno = EINTR;
        return -1;
    }
    return n;
}

static int
ws_gnutls_pending(void *handle)
{
    return (int) gnutls_record_check_pending((gnutls_session_t) handle);
}
#elif defined(HAVE_OPENSSL)
static ssize_t
ws_openssl_read(void *handle, void *buf, size_t len)
{
    return (ssize_t) SSL_read((SSL *) handle, buf, (int) len);
}

static ssize_t
ws_openssl_write(void *handle, const void *buf, size_t len)
{
    return (ssize_t) SSL_write((SSL *) handle, buf, (int) len);
}

static int
ws_openssl_pending(void *handle)
{
    return SSL_pending((SSL *) handle);
}
#endif

static void
ws_attach_ssl(int server)
{
    WebSocket *ws = server_list[server].ws;

    if (!ws || !server_list[server].enable_ssl)
        return;
#if defined(HAVE_SSL)
    if (server_list[server].session)
        ws_set_ssl(ws, (void *) server_list[server].session,
                   ws_gnutls_read, ws_gnutls_write, ws_gnutls_pending);
#elif defined(HAVE_OPENSSL)
    if (server_list[server].ssl_fd)
        ws_set_ssl(ws, (void *) server_list[server].ssl_fd,
                   ws_openssl_read, ws_openssl_write, ws_openssl_pending);
#endif
}
#endif

#if defined(HAVE_SSL)
/*
 * GnuTLS priority string used when SSL_PRIORITY_STRING is unset or
 * invalid: the GnuTLS "NORMAL" set limited to TLS 1.2 and newer, like
 * the OpenSSL backend (some GnuTLS versions still allow TLS 1.0/1.1
 * in NORMAL).
 */
#define SZ_GNUTLS_PRIORITY "NORMAL:-VERS-SSL3.0:-VERS-TLS1.0:-VERS-TLS1.1"
#endif

static	void
login_to_server(int server)
{
#ifdef NON_BLOCKING_CONNECTS
	int	old_serv = server_list[server].close_serv;
#endif
    char *errorstr = NULL;

/**************************** PATCHED by Flier ******************************/
	server_list[server].SZWI = 0;
	server_list[server].SZWho = 0;
	server_list[server].SZUnban = 0;
	server_list[server].ConnectTime = time(NULL);
	server_list[server].compl_last = NULL;
	server_list[server].compl_next = NULL;
	server_list[server].compl_channel = NULL;
/****************************************************************************/
	server_list[server].flags |= LOGGED_IN;
#ifdef NON_BLOCKING_CONNECTS
	set_blocking(server_list[server].read);
	if (server_list[server].read != server_list[server].write)
		set_blocking(server_list[server].write);
	if (old_serv != -1)
	{
#if defined(GKM)
		say("--- closing server %s - changing servers", server_list[server_list[server].close_serv].name);
		if (!(server_list[server_list[server].close_serv].flags & CLOSE_PENDING))
			say("--- uh oh. closing a server that wasn't CLOSE_PENDING");
#endif
		if (server_list[old_serv].flags & CLEAR_PENDING)
			clear_channel_list(old_serv);   /* Channels were
							   transfered -Sol */
		server_list[old_serv].flags &= ~(CLOSE_PENDING|CLEAR_PENDING);
		close_server(old_serv, empty_string);
		server_list[server].close_serv = -1;
		/* should we pause here to let the net catch up with us? */
	}
#if defined(GKM)
	else
	{
		say("--- no server to close in login_to_server()");
	}
#endif
#endif /* NON_BLOCKING_CONNECTS */
/**************************** Patched by Flier ******************************/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
        if (server_list[server].enable_ssl && (server_list[server].flags & SSL_CONNECT)) {
            int err;
            int certstatus;
            char *cafile;
#if defined(HAVE_SSL)
            char *priority;
#endif
#if defined(HAVE_OPENSSL)
            X509 *cert;
#endif

            say("SSL connect in progress ...");
#if defined(HAVE_SSL)
            gnutls_certificate_allocate_credentials(&server_list[server].xcred);

            /* Parity with the OpenSSL backend, which calls
             * SSL_CTX_set_default_verify_paths() unconditionally: load
             * the system trust store (via p11-kit on most distros) so
             * verification works out of the box.  Without this the
             * anchor list was empty unless SSL_CA_FILE was set, and
             * every peer certificate failed with GNUTLS_CERT_INVALID /
             * GNUTLS_CERT_SIGNER_NOT_FOUND.  A failure here is only a
             * warning: a distro GnuTLS built without system-trust
             * support still works if SSL_CA_FILE is configured.
             *
             * NOTE: gnutls_certificate_set_x509_*() return the number
             * of certificates processed on success (possibly 0 if the
             * source held none) and only a *negative* code on error -
             * comparing against GNUTLS_E_SUCCESS would treat every
             * successful load as a failure. */
            err = gnutls_certificate_set_x509_system_trust(server_list[server].xcred);
            if (err < 0)
                say("SSL: warning: cannot load system trust store: %s",
                    gnutls_strerror(err));

            cafile = get_string_var(SSL_CA_FILE_VAR);
            if (cafile && *cafile) {
                err = gnutls_certificate_set_x509_trust_file(server_list[server].xcred,
                                                            cafile,
                                                            GNUTLS_X509_FMT_PEM);
                if (err <= 0) {
                    /* fail closed - the configured CA bundle
                     * could not be loaded (negative = load error, 0 =
                     * the file contained no certificates), so the peer
                     * certificate cannot be verified against it.
                     * Previously the return value was ignored and the
                     * connection proceeded. */
                    say("SSL: cannot load CA file %s: %s", cafile,
                        gnutls_strerror(err));
                    if (get_int_var(SSL_VERIFY_CERTIFICATE_VAR)) {
                        say("SSL: rejecting %s - SSL_VERIFY_CERTIFICATE is ON",
                            server_list[server].name);
                        gnutls_certificate_free_credentials(server_list[server].xcred);
                        server_list[server].xcred = NULL;
                        close_server(server, empty_string);
                        return;
                    }
                }
            }

            gnutls_init(&server_list[server].session, GNUTLS_CLIENT);
            if (tls_name_is_dns(server_list[server].name))
                gnutls_server_name_set(server_list[server].session,
                                       GNUTLS_NAME_DNS,
                                       server_list[server].name,
                                       strlen(server_list[server].name));

            /* Priority selection: honour the user's SSL_PRIORITY_STRING
             * if set (falling back to the GnuTLS default if it fails to
             * parse).  If unset, default to the post-quantum priority
             * string below, silently falling back to the GnuTLS default
             * when it cannot be parsed.
             *
             * Post-quantum posture (updated
             * 2026-12-13 - PQ is now the out-of-the-box default where
             * the backend supports it):
             *   - Default (unset) SSL_PRIORITY_STRING tries
             *     "NORMAL:-VERS-SSL3.0:-VERS-TLS1.0:-VERS-TLS1.1:
             *     +GROUP-X25519-MLKEM768": GnuTLS's modern
             *     baseline (TLS 1.3/1.2 only; no ANON/EXP/NULL/RC4/
             *     3DES/MD5 suites) plus the X25519-MLKEM768 hybrid
             *     key-exchange group.  If the parse fails - i.e. this
             *     libgnutls was built without leancrypto and has no
             *     hybrid ML-KEM groups - we fall back to the plain
             *     GnuTLS default priority with no message, since that
             *     is an expected configuration, not a user error.
             *   - PQ KX depends on how libgnutls was built.  GnuTLS
             *     >= 3.8.9 configured with --with-leancrypto exposes
             *     hybrid ML-KEM groups (GROUP-X25519-MLKEM768,
             *     GROUP-SECP256R1-MLKEM768, GROUP-SECP384R1-MLKEM1024
             *     and friends); GnuTLS builds *without* leancrypto
             *     (e.g. typical distro packages) have no PQ KX at all
             *     - their ML-DSA support covers PQ signatures only
             *     (measured 2026-12-12 against a distro 3.8.12: an
             *     OpenSSL 3.5.5 server offering X25519MLKEM768
             *     negotiated classical ECDHE-SECP256R1).  On such a
             *     build this code degrades to the classical default.
             *   - A bare GROUP-... token at the start of a GnuTLS
             *     priority string is a syntax error - the +GROUP-
             *     form is required.
             *   - The OpenSSL backend already matches this posture:
             *     OpenSSL >= 3.5 enables the X25519MLKEM768 hybrid by
             *     default (see the OpenSSL block below).
             * Negotiated results remain visible via the
             * "SSL: connected ... (group ...)" line after the
             * handshake (see doc/ScrollZ.doc section 8.5). */
            priority = get_string_var(SSL_PRIORITY_STRING_VAR);
            if (priority && *priority) {
                const char *errpos;

                err = gnutls_priority_set_direct(server_list[server].session,
                                                 priority, &errpos);
                if (err != GNUTLS_E_SUCCESS) {
                    say("Error setting SSL priority string, using default: %s",
                        gnutls_strerror(err));
                    gnutls_priority_set_direct(server_list[server].session,
                                               SZ_GNUTLS_PRIORITY, NULL);
                }
            } else if (gnutls_priority_set_direct(server_list[server].session,
                        SZ_GNUTLS_PRIORITY ":+GROUP-X25519-MLKEM768", NULL)
                       != GNUTLS_E_SUCCESS) {
                /* libgnutls has no hybrid ML-KEM group (no leancrypto):
                 * expected, fall back to the classical default. */
                gnutls_priority_set_direct(server_list[server].session,
                                           SZ_GNUTLS_PRIORITY, NULL);
            }

            gnutls_credentials_set(server_list[server].session, GNUTLS_CRD_CERTIFICATE,
                                   server_list[server].xcred);
            gnutls_transport_set_ptr(server_list[server].session,
                                     (gnutls_transport_ptr_t) (long) server_list[server].read);
            err = gnutls_handshake(server_list[server].session);
            if (err != GNUTLS_E_SUCCESS) {
                say("SSL handshake failed with %s: %s", server_list[server].name,
                    gnutls_strerror(err));
                gnutls_deinit(server_list[server].session);
                gnutls_certificate_free_credentials(server_list[server].xcred);
                server_list[server].session = NULL;
                server_list[server].xcred = NULL;
                close_server(server, empty_string);
                return;
            }

            say_peer_cert_chain(server_list[server].session,
                                server_list[server].name);
            err = gnutls_certificate_verify_peers2(server_list[server].session,
                                                   &certstatus);
            if (err != GNUTLS_E_SUCCESS) {
                /* fail closed - a failed verification call (e.g.
                 * the server presented no certificate at all) counts as a
                 * verification failure.  Previously this was silently
                 * skipped (fail open). */
                say("SSL: certificate verification failed with %s: %s",
                    server_list[server].name, gnutls_strerror(err));
                if (get_int_var(SSL_VERIFY_CERTIFICATE_VAR)) {
                    say("SSL: rejecting %s - SSL_VERIFY_CERTIFICATE is ON",
                        server_list[server].name);
                    close_server(server, empty_string);
                    return;
                }
            } else if (CheckCertValidityGnuTLS(server_list[server].name,
                                              certstatus,
                                              server_list[server].session,
                                              &errorstr)) {
                if (get_int_var(SSL_VERIFY_CERTIFICATE_VAR)) {
                    close_server(server, empty_string);
                    say("Connection closed from %s: %s",
                        server_list[server].name,
                        errorstr ? errorstr : "N/A");
                    new_free(&errorstr);
                    return;
                }
                new_free(&errorstr);
            } else {
                new_free(&errorstr);
            }

            /* Report the negotiated TLS parameters - in particular the
             * key exchange group - so the user can see what was actually
             * used, e.g. whether the default post-quantum hybrid group
             * (X25519-MLKEM768, see the priority-selection note above)
             * was negotiated, or a classical group (server without PQ
             * support, or a libgnutls built without leancrypto).  One
             * line per connection, mirroring the notice UnrealIRCd
             * sends server-side (src/modules/nick.c). */
            {
                const char *grp = gnutls_group_get_name(
                                      gnutls_group_get(server_list[server].session));
                say("SSL: connected to %s with %s (group %s)",
                    server_list[server].name,
                    gnutls_protocol_get_name(
                        gnutls_protocol_get_version(server_list[server].session)),
                    grp ? grp : "?");
            }
#elif defined(HAVE_OPENSSL)
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
            OPENSSL_init_ssl(OPENSSL_INIT_SSL_DEFAULT, NULL);
#else
            SSLeay_add_ssl_algorithms();
            SSL_load_error_strings();
#endif
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
            server_list[server].ctx = SSL_CTX_new(TLS_client_method());
#else
            server_list[server].ctx = SSL_CTX_new(SSLv23_client_method());
#endif
            CHK_NULL(server_list[server].ctx);

            /* Enforce minimum TLS 1.2 */
#if OPENSSL_VERSION_NUMBER >= 0x10101000L
            SSL_CTX_set_min_proto_version(server_list[server].ctx, TLS1_2_VERSION);
#elif OPENSSL_VERSION_NUMBER >= 0x10000000L
            SSL_CTX_set_options(server_list[server].ctx, SSL_OP_NO_SSLv2 | SSL_OP_NO_SSLv3 | SSL_OP_NO_TLSv1 | SSL_OP_NO_TLSv1_1);
#endif

            /* Post-quantum posture: no group
             * list is set on purpose.  OpenSSL >= 3.5 negotiates the
             * hybrid X25519MLKEM768 group (ML-KEM-768 + X25519,
             * RFC 9794) by default for TLS 1.3 - verified against
             * OpenSSL 3.5.5 by tools/pq-tls-test.py.  TLS 1.2 remains
             * classical ECDHE: post-quantum key exchange is TLS 1.3-only
             * in TLS, an inherent limitation.  If a future OpenSSL ever
             * changes the default, add an explicit
             * SSL_CTX_set1_groups_list() policy here (PQ group first). */

            server_list[server].ssl_fd = SSL_new(server_list[server].ctx);
            CHK_NULL(server_list[server].ssl_fd);
            if (tls_name_is_dns(server_list[server].name))
                SSL_set_tlsext_host_name(server_list[server].ssl_fd,
                                         server_list[server].name);

            /* Use SSL_VERIFY_NONE so that SSL_connect() succeeds even with
             * self-signed certs (common for IRC bouncers like ZNC).
             * Certificate verification is done manually below, controlled
             * by the SSL_VERIFY_CERTIFICATE setting (default: enabled). */
            SSL_CTX_set_verify(server_list[server].ctx, SSL_VERIFY_NONE, NULL);
            SSL_CTX_set_default_verify_paths(server_list[server].ctx);
            cafile = get_string_var(SSL_CA_FILE_VAR);
            if (cafile && *cafile) {
                if (!SSL_CTX_load_verify_locations(server_list[server].ctx,
                                                   cafile,
                                                   NULL)) {
                    /* fail closed - the configured CA bundle
                     * could not be loaded, so the peer certificate cannot
                     * be verified against it.  Previously the return value
                     * was ignored and the connection proceeded. */
                    say("SSL: cannot load CA file %s: %s", cafile,
                        ERR_error_string(ERR_get_error(), NULL));
                    if (get_int_var(SSL_VERIFY_CERTIFICATE_VAR)) {
                        say("SSL: rejecting %s - SSL_VERIFY_CERTIFICATE is ON",
                            server_list[server].name);
                        SSL_free(server_list[server].ssl_fd);
                        server_list[server].ssl_fd = NULL;
                        SSL_CTX_free(server_list[server].ctx);
                        server_list[server].ctx = NULL;
                        close_server(server, empty_string);
                        return;
                    }
                }
            }

            SSL_set_fd(server_list[server].ssl_fd, server_list[server].read);
            err = SSL_connect(server_list[server].ssl_fd);
            if (err <= 0) {
                int ssl_err = SSL_get_error(server_list[server].ssl_fd, err);
                say("SSL connect failed with %s (error %d)",
                    server_list[server].name, ssl_err);
                SSL_free(server_list[server].ssl_fd);
                server_list[server].ssl_fd = NULL;
                SSL_CTX_free(server_list[server].ctx);
                server_list[server].ctx = NULL;
                close_server(server, empty_string);
                return;
            }

#if OPENSSL_VERSION_NUMBER >= 0x30000000L
            cert = SSL_get1_peer_certificate(server_list[server].ssl_fd);
#else
            cert = SSL_get_peer_certificate(server_list[server].ssl_fd);
#endif
            if (!cert) {
                /* fail closed - a missing peer certificate is a
                 * hard failure when verification is enabled.  Previously
                 * the whole check was skipped for a NULL cert (fail open). */
                if (get_int_var(SSL_VERIFY_CERTIFICATE_VAR)) {
                    say("SSL: %s presented no certificate - rejecting "
                        "(SSL_VERIFY_CERTIFICATE is ON)",
                        server_list[server].name);
                    SSL_free(server_list[server].ssl_fd);
                    server_list[server].ssl_fd = NULL;
                    SSL_CTX_free(server_list[server].ctx);
                    server_list[server].ctx = NULL;
                    close_server(server, empty_string);
                    return;
                }
                say("SSL: %s presented no certificate",
                    server_list[server].name);
            } else {
                certstatus = SSL_get_verify_result(server_list[server].ssl_fd);
                say_peer_cert_chain(server_list[server].ssl_fd,
                                    server_list[server].name);
                if (CheckCertValidityOpenSSL(server_list[server].name,
                                             certstatus,
                                             cert,
                                             &errorstr)) {
                    if (get_int_var(SSL_VERIFY_CERTIFICATE_VAR)) {
                        X509_free(cert);
                        close_server(server, empty_string);
                        say("Connection closed from %s: %s",
                            server_list[server].name,
                            errorstr ? errorstr : "N/A");
                        new_free(&errorstr);
                        return;
                    }
                }
                new_free(&errorstr);
                X509_free(cert);
            }

            /* Report the negotiated TLS parameters (GnuTLS counterpart
             * above).  SSL_get_negotiated_group()/SSL_group_to_name()
             * are OpenSSL 3.0+; hybrid PQ group names such as
             * X25519MLKEM768 are dynamically allocated NIDs, so the
             * name lookup must go through SSL_group_to_name(). */
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
            {
                int gnid = SSL_get_negotiated_group(server_list[server].ssl_fd);
                const char *grp = gnid ?
                    SSL_group_to_name(server_list[server].ssl_fd, gnid) : NULL;
                say("SSL: connected to %s with %s (group %s)",
                    server_list[server].name,
                    SSL_get_version(server_list[server].ssl_fd),
                    grp ? grp : "?");
            }
#else
            say("SSL: connected to %s with %s",
                server_list[server].name,
                SSL_get_version(server_list[server].ssl_fd));
#endif
#endif

            server_list[server].flags &= ~SSL_CONNECT;
        }

        /* wss://: route the WebSocket's I/O through the TLS session
	 * before the WebSocket handshake runs. */
        ws_attach_ssl(server);
#endif
/**** WebSocket (IRCv3 ws://) support ******************************
		 * Complete the WebSocket handshake (RFC 6455) before any IRC
		 * traffic is sent. On failure tear the connection down the
		 * same way the SSL handshake failure path does.
		 ************************************************************/
	if (server_list[server].ws_mode && server_list[server].ws)
	{
		if (ws_client_handshake(server_list[server].ws,
					server_list[server].name,
					server_list[server].port,
					server_list[server].ws_path))
		{
			ws_free(server_list[server].ws);
			server_list[server].ws = (WebSocket *) 0;
			close_server(server, empty_string);
			return;
		}
	}
/****************************************************************************/
	irc2_login_to_server(server);
}

static	void
irc2_login_to_server(int server)
{
/**** PATCHED by Flier: SASL (RFC 4422) client authentication ****/
	if (sasl_start(server))
		return;
/****************************************************************************/
	if (server_list[server].password)
		send_to_server("PASS %s", server_list[server].password);
	send_to_server("NICK %s", server_list[server].nickname);
	send_to_server("USER %s %s %s :%s", username,
		(send_umode && *send_umode) ? send_umode : hostname,
		server_list[server].name, realname);
}

/*
 * get_connected: This function connects the primary server for IRCII.  It
 * attempts to connect to the given server.  If this isn't possible, it
 * traverses the server list trying to keep the user connected at all cost.
 * oldconn is set if this connection is really an old connection being
 * resurected (eg. connection to server failed).
 */
void
get_connected(int server, int oldconn)
{
	int	s,
		ret = -1;

        if (server_list)
	{
		int	already_connected = 0;

/**************************** PATCHED by Flier ******************************/
		/*if (server == number_of_servers)*/
                if (server >= number_of_servers)
/****************************************************************************/
			server = 0;
		else if (server < 0)
			server = number_of_servers - 1;
		s = server;
		if (connect_to_server(server_list[server].name, server_list[server].port, server_list[server].nickname, server_list[server].group, primary_server))
		{
			while (server_list[server].read == -1)
			{
				server++;
				if (server == number_of_servers)
					server = 0;
				if (server == s)
				{
					clean_whois_queue();
					say("Use /SERVER to connect to a server");
					break;
				}
				from_server = server;
				already_connected = is_server_connected(server);
				ret = connect_to_server(server_list[server].name, server_list[server].port, server_list[server].nickname, server_list[server].group, primary_server);
			}
			if (!ret)
				from_server = server;
			else
				from_server = -1;
		}
 		if (from_server != -1) {
 			int flags;

			flags = (already_connected ? 0 : WIN_TRANSFER) |
                                (oldconn ? WIN_OLDCONN : 0);
			window_set_server(-1, from_server, flags);
/**************************** PATCHED by Flier ******************************/
                        if (flags & WIN_OLDCONN) switch_channels(0, NULL);
/****************************************************************************/
 		}
	}
	else
	{
		clean_whois_queue();
		say("Use /SERVER to connect to a server");
	}
}

#ifdef SERVERS_FILE
/*
 * read_server_file: reads hostname:portnum:password:nickname:group server
 * information from a file and adds this stuff to the server list.  See
 * build_server_list()
 */
int
read_server_file(void)
{
	FILE *fp;
	char format[11];
	char *file_path = (char *) 0;
	char	buffer[BIG_BUFFER_SIZE+1];

	malloc_strcpy(&file_path, irc_lib);
	malloc_strcat(&file_path, SERVERS_FILE);
	snprintf(format, sizeof format, "%%%ds", BIG_BUFFER_SIZE);
	fp = fopen(file_path, "r");
	new_free(&file_path);
	if ((FILE *) 0 != fp)
	{
		while (fscanf(fp, format, buffer) != EOF)
			build_server_list(buffer);
		fclose(fp);
		return (0);
	}
	return (1);
}
#endif

/* display_server_list: just guess what this does */
void
display_server_list(void)
{
	int	i;
/**************************** Patched by Flier ******************************/
        time_t  timediff;
        char    tmpbuf[mybufsize / 4];
/****************************************************************************/
        char    tmpbuf2[mybufsize / 8];

	if (server_list)
	{
		if (from_server != -1)
			say("Current server: %s %d",
					server_list[from_server].name,
					server_list[from_server].port);
		else
			say("Current server: <None>");
		if (primary_server != -1)
			say("Primary server: %s %d",
				server_list[primary_server].name,
				server_list[primary_server].port);
		else
			say("Primary server: <None>");
		say("Server list:");
		for (i = 0; i < number_of_servers; i++)
		{
/**************************** Patched by Flier ******************************/
                        if (server_list[i].ConnectTime) {
                            int timedays, timehours, timeminutes;

                            timediff = time(NULL) - server_list[i].ConnectTime;
                            timedays = timediff / 86400;
                            timehours = (timediff / 3600) % 24;
                            timeminutes = (timediff / 60) % 60;
                            snprintf(tmpbuf,sizeof(tmpbuf),"| connected %dd %02dh %02dm",
                                    timedays, timehours, timeminutes);
                        }
                        else {
                            timediff = 0;
                            *tmpbuf = '\0';
                        }
                        if (server_list[i].group)
                            snprintf(tmpbuf2, sizeof(tmpbuf2), "[%s] ", server_list[i].group);
                        else *tmpbuf2 = '\0';
/****************************************************************************/
			if (!server_list[i].nickname)
			{
/**************************** Patched by Flier ******************************/
				/*say("\t%d) %s %d%s", i,*/
				say("\t%c%d) %s %d %s%s",
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                                        server_list[i].enable_ssl ? '!' :
                                        (server_list[i].enable_ws ? 'W' : ' '),
#else
                                        server_list[i].enable_ws ? 'W' : ' ',
#endif
                                        i,
/****************************************************************************/
					server_list[i].name,
					server_list[i].port,
					tmpbuf2,
/**************************** Patched by Flier ******************************/
					/*server_list[i].read == -1 ? " (not connected)" : "");*/
					server_list[i].read == -1 ? "(not connected)" : tmpbuf);
/****************************************************************************/
			}
			else
			{
				if (server_list[i].read == -1)
/**************************** Patched by Flier ******************************/
					/*say("\t%d) %s %d (was %s)", i,*/
					say("\t%c%d) %s %d %s(was %s)",
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                                                server_list[i].enable_ssl ? '!' :
                                                (server_list[i].enable_ws ? 'W' : ' '),
#else
                                                server_list[i].enable_ws ? 'W' : ' ',
#endif
                                                i,
/****************************************************************************/
						server_list[i].name,
						server_list[i].port,
						tmpbuf2,
						server_list[i].nickname);
				else
/**************************** Patched by Flier ******************************/
					/*say("\t%d) %s %d (%s)", i,*/
					say("\t%c%d) %s %d %s(%s) %s",
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                                                server_list[i].enable_ssl ? '!' :
                                                (server_list[i].enable_ws ? 'W' : ' '),
#else
                                                server_list[i].enable_ws ? 'W' : ' ',
#endif
                                                i,
/****************************************************************************/
						server_list[i].name,
						server_list[i].port,
/**************************** Patched by Flier ******************************/
						/*server_list[i].nickname);*/
						tmpbuf2,
						server_list[i].nickname, tmpbuf);
/****************************************************************************/
			}
#ifdef GKM
/**************************** Patched by Flier ******************************/
			/*say("\t\tflags: %s%s%s%s%s%s%s",
				server_list[i].flags & SERVER_2_6_2 ? "SERVER_2_6_2 " : "",
				server_list[i].flags & USER_MODE_I ? "USER_MODE_I " : "",
				server_list[i].flags & USER_MODE_W ? "USER_MODE_W " : "",
				server_list[i].flags & USER_MODE_S ? "USER_MODE_S " : "",
				server_list[i].flags & CLOSE_PENDING ? "CLOSE_PENDING " : "",
				server_list[i].flags & CLEAR_PENDING ? "CLEAR_PENDING " : "",
				server_list[i].flags & LOGGED_IN ? "LOGGED_IN " : "" );*/
			say("\t\tflags: %s%s%s%s",
				server_list[i].flags & SERVER_2_6_2 ? "SERVER_2_6_2 " : "",
				server_list[i].flags & CLOSE_PENDING ? "CLOSE_PENDING " : "",
				server_list[i].flags & CLEAR_PENDING ? "CLEAR_PENDING " : "",
				server_list[i].flags & LOGGED_IN ? "LOGGED_IN " : "" );
/****************************************************************************/
			say("\t\tclose_serv=%d, connected=%d, read=%d, eof=%d", server_list[i].close_serv, server_list[i].connected, server_list[i].read, server_list[i].eof);
#endif
		}
	}
	else
		say("The server list is empty");
}

void
MarkAllAway(char *command, char *message)
{
	int	old_server;

	old_server = from_server;
	for (from_server=0; from_server<number_of_servers; from_server++)
	{
/**************************** PATCHED by Flier ******************************/
		/*if (is_server_connected(from_server))
			send_to_server("%s :%s", command, message);*/
            	if (message && *message) {
                    malloc_strcpy(&(server_list[from_server].away), message);
                    if (is_server_connected(from_server)) {
                        send_to_server("%s :%s", command, message);
#ifdef CELE
                        SentAway++;
#endif
                    }
                }
                else if (is_server_connected(from_server))
                    send_to_server("%s", command);
/****************************************************************************/
	}
	from_server = old_server;
}


/*
 * set_server_password: this sets the password for the server with the given
 * index.  If password is null, the password for the given server is returned
 */
char	*
set_server_password(int server_index, char *password)
{

	if (server_list)
	{
		if (password)
			malloc_strcpy(&(server_list[server_index].password), password);
		return (server_list[server_index].password);
	}
	else
		return ((char *) 0);
}

/*
 * server: the /SERVER command. Read the SERVER help page about
 */
/*ARGSUSED*/
void
servercmd(char *command, char *args, char *subargs)
{
	char	*server,
		*port,
		*password = (char *) 0,
		*nick = (char *) 0,
		*group = (char *) 0;
	int	port_num,
		i,
		new_server_flags;
/**** WebSocket (IRCv3 ws://) support: was an explicit port given? ****/
	int	port_given = 0;

/**************************** Patched by Flier ******************************/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
        SSLconnect = 0;
#endif
/****************************************************************************/
/**** WebSocket (IRCv3 ws://) support ****/
        WSconnect = 0;
        WSpath[0] = '\0';
/**** WebSocket (IRCv3 wss://) support ****/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
        WSSconnect = 0;
#endif
/****************************************************************************/
	if ((server = next_arg(args, &args)) != NULL)
	{
		while (*server == '-')
		{
 			size_t	len;

			/*
			 * old usage of `/server -' handled here.
			 */
			if (*++server == '\0')
			{
				get_connected(primary_server - 1, 0);
				return;
			}
			upper(server);
			len = strlen(server);
			/*
			 * just don't return if you want to perform some action in one of
			 * the flag handling sections.
			 */
			if (!strncmp(server, "DELETE", len))
			{
				if ((server = next_arg(args, &args)) != NULL)
				{
					if ((i = parse_server_index(server)) == -1)
					{
						if (-1 == (i = find_in_server_list(server, 0, 0)))
						{
							say("No such server in list");
							return;
						}
					}
					if (server_list[i].connected ||
                                            (server_list[i].flags & CLOSE_PENDING))
					{
						say("Can not delete server that is already open");
						return;
					}
                                        if (server_list[i].read >= 0) {
                                            say("Can not delete server while connection is in progress");
                                            return;
                                        }
					remove_from_server_list(i);
					return;
				}
				say("Need server number for -DELETE");
				return;
			}
/**************************** Patched by Flier ******************************/
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
                        else if (!strncmp(server, "SSL", len)) SSLconnect = 1;
#endif
/**** WebSocket (IRCv3 ws://) support ****/
			else if (!strncmp(server, "WS", len)) WSconnect = 1;
/****************************************************************************/
			else
			{
				say("SERVER: %s is an unknown flag", server);
				return;
			}
			if ((server = next_arg(args, &args)) == NULL)
			{
				say("SERVER: need a server name");
				return;
			}
		}

/**** WebSocket (IRCv3 ws://) support ******************************
		 * /server ws://host[:port] [password [nick]] -- strip the URI
		 * scheme and remember that a WebSocket connection was asked
		 * for. wss:// does the same and upgrades the connection to
		 * TLS (default port 443) before the WebSocket handshake.
		 ***********************************************************/
		if (!strncasecmp(server, "ws://", 5))
		{
			server += 5;
			WSconnect = 1;
		}
		else if (!strncasecmp(server, "wss://", 6))
		{
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
			server += 6;
			WSconnect = 1;
			WSSconnect = 1;
#else
			say("SERVER: wss:// (WebSocket over TLS) requires a build with SSL support");
			return;
#endif
		}
/****************************************************************************/
/**** reject control characters in the server name
	 * before it is parsed or stored (CR/LF injection into the
	 * WebSocket request line / Host: header on ws://, wss://). ****/
		if (server_name_has_ctrl(server))
		{
			say("SERVER: server name contains invalid characters");
			WSconnect = 0;
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
			WSSconnect = 0;
#endif
			return;
		}
/****************************************************************************/
/**** WebSocket (IRCv3 ws://) support: ws://host/path[:port] ****/
		if (WSconnect && ws_split_path(server, WSpath) < 0)
		{
			say("SERVER: invalid WebSocket path");
			WSconnect = 0;
			WSpath[0] = '\0';
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
			WSSconnect = 0;
#endif
			return;
		}
/****************************************************************************/

		if (index(server, ':') != NULL)
		{
			parse_server_info(&server, &port, &password, &nick, &group);
			if (!strlen(server))
			{
				say("Server name required");
/**** WebSocket (IRCv3 ws://) support: don't leak the request ****/
				WSconnect = 0;
/****************************************************************************/
				return;
			}
			if (port && *port) {
				port_num = atoi(port);
				port_given = (port_num != 0);
				if (!port_num)
					port_num = irc_port;
			} else
				port_num = irc_port;
		}
		else
		{
			if ((port = next_arg(args, &args)) != NULL)
			{
				port_num = atoi(port);
				port_given = (port_num != 0);
				if (!port_num)
					port_num = irc_port;
				if ((password = next_arg(args, &args)) != NULL)
					nick = next_arg(args, &args);
			}
			else
				port_num = -1;
		}
/**** WebSocket (IRCv3 ws://) support: IRCv3 default ports when none
	 * given -- 80 for ws://, 443 for wss:// (TLS).
	 **************************************************************/
		if (WSconnect && !port_given)
		{
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
			port_num = WSSconnect ? 443 : 80;
#else
			port_num = 80;
#endif
		}
/****************************************************************************/

		if (nick && *nick)
			malloc_strcpy(&connect_next_nick, nick);
		if (password && *password)
			malloc_strcpy(&connect_next_password, password);

		if (*server == '+' || *server == '=' || *server == '~')
		{
			if (*(server+1))
			{
				char	servinfo[INPUT_BUFFER_SIZE+1];

				if (*server == '+')
					server++;
				/* Reconstitute whole server info so
				  window_get_connected can parse it -Sol */
				snprintf(servinfo, sizeof servinfo, "%s:%d:%s:%s:%s",
					FormatServerName(server), port_num,
					password ? password : empty_string,
					nick ? nick : empty_string,
					group ? group : empty_string);
				window_get_connected(curr_scr_win, servinfo, -1, (char *) 0);
			}
			else
/**************************** PATCHED by Flier ******************************/
				/*get_connected(primary_server + 1, 0);*/
                                get_connected(primary_server + 1 +
                                              (primary_server == -1 ? 1 + (rand() % (number_of_servers ? number_of_servers : 1)) : 0), 0);
/****************************************************************************/
			return;
		}
		/*
		 * work in progress.. window->prev_server needs to be set for
		 * all windows that used to be associated with a server as it
		 * switches [successfully] to a new server.
		 * this'll be fun since that can happen in server.c and
		 * window.c and non-blocking-connects will throw yet another
		 * wrench into things since we only want it to happen on
		 * a successful connect. - gkm
		 */
		else if (*server == '.')
		{
			if (*(++server))
			{
				say("syntax error - nothing may be specified after the '.'");
				return;
			}
			if (current_screen && curr_scr_win && curr_scr_win->prev_server != -1)
			{
				window_restore_server(curr_scr_win->prev_server);
				window_get_connected(curr_scr_win, NULL, curr_scr_win->server, (char *) 0);
			}
			else
				say("No server previously in use in this window");
			return;
		}
		if ((i = parse_server_index(server)) != -1)
		{
			server = server_list[i].name;
			if (server_list[i].port != -1)
				port_num = server_list[i].port;
			if (server_list[i].nickname && !nick)
				nick = server_list[i].nickname;
		}
		else
			i = find_in_server_list(server, port_num, nick);
		if (is_server_connected(i))
		{
			/*
			 * We reset the log level only if the "new" server
			 * already has windows associated with it : here it's
			 * equivalent to its already being connected. -Sol
			 */
			new_server_flags = 0;
		}
		else
			new_server_flags = WIN_TRANSFER;
		if (connect_to_server(server, port_num, nick, group, primary_server) != -1)
		{
			if (primary_server > -1 && from_server != primary_server &&
			    !server_list[from_server].away && server_list[primary_server].away)
				malloc_strcpy(&server_list[from_server].away, server_list[primary_server].away);
			window_set_server(-1, from_server, new_server_flags);
		}
	}
	else
		display_server_list();
}

/*
 * flush_server: eats all output from server, until there is at least a
 * second delay between bits of servers crap... useful to abort a /links.
 */
void
flush_server(void)
{
	fd_set rd;
	struct timeval time_out;
	int	flushing = 1;
	int	des;
	int	old_timeout;
	char	buffer[BIG_BUFFER_SIZE+1];

	if ((des = server_list[from_server].read) == -1)
		return;
	time_out.tv_usec = 0;
	time_out.tv_sec = 1;
	old_timeout = dgets_timeout(1);
	while (flushing)
	{
		FD_ZERO(&rd);
		FD_SET(des, &rd);
		switch (new_select(&rd, (fd_set *) 0, &time_out))
		{
		case -1:
		case 0:
			flushing = 0;
			break;
		default:
			if (FD_ISSET(des, &rd))
			{
				if (0 == dgets(buffer, BIG_BUFFER_SIZE, des,
						(char *) 0))
					flushing = 0;

			}
			break;
		}
	}
	/* make sure we've read a full line from server */
	FD_ZERO(&rd);
	FD_SET(des, &rd);
	if (new_select(&rd, (fd_set *) 0, &time_out) > 0)
		dgets(buffer, BIG_BUFFER_SIZE, des, (char *) 0);
	(void) dgets_timeout(old_timeout);
}

/*
 * set_server_whois: sets the whois value for the given server index.  If the
 * whois value is 0, it assumes the server doesn't send End of WHOIS commands
 * and the whois.c routines use the old fashion way of getting whois info. If
 * the whois value is non-zero, then the server sends End of WHOIS and things
 * can be done more effienciently
 */
void
set_server_whois(int server_index, int value)
{
	server_list[server_index].whois = value;
}

/* get_server_whois: Returns the whois value for the given server index */
int
get_server_whois(int server_index)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	return (server_list[server_index].whois);
}


void
set_server_2_6_2(int server_index, int value)
{
	set_server_flag(server_index, SERVER_2_6_2, value);
}

int
get_server_2_6_2(int server_index)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	return (get_server_flag(server_index, SERVER_2_6_2));
}

void
set_server_flag(int server_index, int flag, int value)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	if (value)
		server_list[server_index].flags |= flag;
	else
		server_list[server_index].flags &= ~flag;
}

int
get_server_flag(int server_index, int value)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	return server_list[server_index].flags & value;
}

/**************************** PATCHED by Flier ******************************/
void set_server_umode_flag(int server_index, int flag, int add)
{
    int flagvalue;
    int *flags;
    char c = '`';

    if (server_index == -1 || !is_server_ok(server_index)) server_index = primary_server;
    if (isupper(flag) || (flag == '@')) {
        c = '?';
        flags = &server_list[server_index].umodeflags2;
    }
    else flags = &server_list[server_index].umodeflags;
    flagvalue = 1 << (flag - c - 1);
    if (add) *flags |= flagvalue;
    else *flags &= ~flagvalue;
}

int get_server_umode_flag(int server_index, int flag)
{
    int flagvalue;
    int flags;
    char c = '`';

    if (server_index == -1 || !is_server_ok(server_index)) server_index = primary_server;
    if (isupper(flag) || (flag == '@')) {
        c = '?';
        flags = server_list[server_index].umodeflags2;
    }
    else flags = server_list[server_index].umodeflags;
    flagvalue = 1 << (flag - c - 1);
    return(flags & flagvalue);
}
/****************************************************************************/

/*
 * get_server_password: get the password for this server.
 */
char *
get_server_password(int server_index)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	return (server_list[server_index].password);
}

/*
 * get_server_group: get the group for this server.
 */
char *
get_server_group(int server_index)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	return (server_list[server_index].group);
}

/*
 * set_server_version: Sets the server version for the given server type.  A
 * zero version means pre 2.6, a one version means 2.6 aso. (look server.h
 * for typedef)
 */
void
set_server_version(int server_index, int version)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	server_list[server_index].version = version;
}

/*
 * get_server_version: returns the server version value for the given server
 * index
 */
int
get_server_version(int server_index)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	if (server_index == -1)
		return DEFAULT_SERVER_VER;
	else
		return (server_list[server_index].version);
}

/* get_server_name: returns the name for the given server index */
char	*
get_server_name(int server_index)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	return(FormatServerName(server_list[server_index].name));
}

/* set_server_itsname: returns the server's idea of its name */
char	*
get_server_itsname(int server_index)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	if (server_list[server_index].itsname)
		return server_list[server_index].itsname;
	else if (server_list[server_index].name)
		return server_list[server_index].name;
	else
		return "<None>";
}

void
set_server_itsname(int server_index, char *name)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	malloc_strcpy(&server_list[server_index].itsname, name);
}

/*
 * is_server_open: Returns true if the given server index represents a server
 * with a live connection, returns false otherwise
 */
int
is_server_open(int server_index)
{
	if (!is_server_ok(server_index))
		return (0);
	return (server_list[server_index].read != -1);
}

/**************************** PATCHED by Flier ******************************/
/*
 * is_server_valid: Returns true if the given server index is valid
 */
int is_server_valid(int server_index)
{
    if (server_index < 0 || server_index >= number_of_servers)
        return(0);
    return(1);
}
/****************************************************************************/

/**************************** PATCHED by Flier ******************************/
int is_server_ok(int server_index) {
    if (server_list == NULL) return(0);
    if (is_server_valid(server_index) == 0) return(0);
    return(1);
}
/****************************************************************************/

/*
 * is_server_connected: returns true if the given server is connected.  This
 * means that both the tcp connection is open and the user is properly
 * registered
 */
int
is_server_connected(int server_index)
{
/**************************** PATCHED by Flier ******************************/
	/*if (server_index < 0)
		return (0);*/
    if (!is_server_ok(server_index)) return(0);
/****************************************************************************/
	return (server_list[server_index].connected && (server_list[server_index].flags & LOGGED_IN));
}

/* get_server_port: Returns the connection port for the given server index */
int
get_server_port(int server_index)
{
    if (server_index == -1 || !is_server_ok(server_index))
        server_index = primary_server;
/**************************** PATCHED by Flier ******************************/
    if (!is_server_ok(server_index)) return(0);
/****************************************************************************/
	return (server_list[server_index].port);
}

/*
 * get_server_nickname: returns the current nickname for the given server
 * index
 */
char	*
get_server_nickname(int server_index)
{
/**************************** PATCHED by Flier ******************************/
    if (!is_server_ok(server_index))
        return(nickname);
/****************************************************************************/
	if ((server_index != -1) && server_list[server_index].nickname)
		return (server_list[server_index].nickname);
	else
		return (nickname);
}



/* get_server_qhead - get the head of the whois queue */
WhoisQueue *
get_server_qhead(int server_index)
{
    if (server_index != -1)
/**************************** PATCHED by Flier ******************************/
    {
        if (!is_server_ok(server_index)) return(0);
/****************************************************************************/
        return server_list[server_index].WQ_head;
/**************************** PATCHED by Flier ******************************/
    }
/****************************************************************************/
    else
        return WQ_head;
}

/* get_server_whois_stuff */
WhoisStuff *
get_server_whois_stuff(int server_index)
{
	if (server_index == -1 || !is_server_ok(server_index))
		server_index = primary_server;
	return &server_list[server_index].whois_stuff;
}

/* get_server_qtail - get the tail of the whois queue */
WhoisQueue *
get_server_qtail(int server_index)
{
    if (server_index != -1)
/**************************** PATCHED by Flier ******************************/
    {
        if (!is_server_ok(server_index)) return(0);
/****************************************************************************/
        return server_list[server_index].WQ_tail;
/**************************** PATCHED by Flier ******************************/
    }
/****************************************************************************/
    else
        return WQ_tail;
}



/* set_server_qhead - set the head of the whois queue */
void
set_server_qhead(int server_index, WhoisQueue *value)
{
    if (server_index != -1)
/**************************** PATCHED by Flier ******************************/
    {
        if (!is_server_ok(server_index)) return;
/****************************************************************************/
        server_list[server_index].WQ_head = value;
/**************************** PATCHED by Flier ******************************/
    }
/****************************************************************************/
    else
        WQ_head = value;
}

/* set_server_qtail - set the tail of the whois queue */
void
set_server_qtail(int server_index, WhoisQueue *value)
{
    if (server_index != -1)
/**************************** PATCHED by Flier ******************************/
    {
        if (!is_server_ok(server_index)) return;
/****************************************************************************/
        server_list[server_index].WQ_tail = value;
/**************************** PATCHED by Flier ******************************/
    }
/****************************************************************************/
    else
        WQ_tail = value;
}



/*
 * get_server_operator: returns true if the user has op privs on the server,
 * false otherwise
 */
int
get_server_operator(int server_index)
{
/**************************** PATCHED by Flier ******************************/
    if (!is_server_ok(server_index)) return(0);
/****************************************************************************/
	return (server_list[server_index].operator);
}

/*
 * set_server_operator: If flag is non-zero, marks the user as having op
 * privs on the given server.
 */
void
set_server_operator(int server_index, int flag)
{
/**************************** PATCHED by Flier ******************************/
    if (!is_server_ok(server_index)) return;
/****************************************************************************/
	server_list[server_index].operator = flag;
}

/*
 * set_server_nickname: sets the nickname for the given server to nickname.
 * This nickname is then used for all future connections to that server
 * (unless changed with NICK while connected to the server
 */
void
set_server_nickname(int server_index, char *nick)
{
    if (server_index != -1)
    {
/**************************** PATCHED by Flier ******************************/
        if (is_server_ok(server_index)) {
/****************************************************************************/
            malloc_strcpy(&(server_list[server_index].nickname), nick);
            if (server_index == primary_server)
                malloc_strcpy(&nickname, nick);
/**************************** PATCHED by Flier ******************************/
        }
/****************************************************************************/
    }
    update_all_status(0);
}

void
set_server_motd(int server_index, int flag)
{
/**************************** PATCHED by Flier ******************************/
	/*if (server_index != -1)*/
    if (!is_server_ok(server_index)) return;
/****************************************************************************/
    server_list[server_index].motd = flag;
}

int
get_server_motd(int server_index)
{
/**************************** PATCHED by Flier ******************************/
	/*if (server_index != -1)*/
    if (!is_server_ok(server_index)) return(0);
/****************************************************************************/
    return(server_list[server_index].motd);
	return (0);
}

void
server_is_connected(int server_index, int value)
{
/**************************** PATCHED by Flier ******************************/
    if (!is_server_ok(server_index)) return;
/****************************************************************************/
    server_list[server_index].connected = value;
    if (value)
        server_list[server_index].eof = 0;
}

extern int in_redirect;
/* send_to_server: sends the given info the the server */
void
#ifdef HAVE_STDARG_H
send_to_server(char *format, ...)
#else
send_to_server(format, arg1, arg2, arg3, arg4, arg5,
		arg6, arg7, arg8, arg9, arg10)
	char	*format;
	char	*arg1,
		*arg2,
		*arg3,
		*arg4,
		*arg5,
		*arg6,
		*arg7,
		*arg8,
		*arg9,
		*arg10;
#endif
{
	static	int	in_send_to_server = 0;
	char	lbuf[BIG_BUFFER_SIZE + 1];	/* make this buffer *much*
						 * bigger than needed */
	char	*buf = lbuf;
	int	des;
	size_t	len;
	int	server = from_server;

	if (in_send_to_server)
		return;
	bzero(lbuf, sizeof(lbuf));
	in_send_to_server = 1;
	if (server == -1)
		server = primary_server;
	if (server != -1 && ((des = server_list[server].write) != -1) &&
	    (server_list[server].flags & LOGGED_IN) )
	{
		server_list[server].sent = 1;
#ifdef HAVE_STDARG_H
 /**** PATCHED (static analysis): confine va_start/va_end to
	 * the block that needs them, so no exit path leaks the va_list. */
		{
			va_list vlist;

			va_start(vlist, format);
			vsnprintf(buf, sizeof lbuf, format, vlist);
			va_end(vlist);
		}
#else

		snprintf(buf, sizeof lbuf, format, arg1, arg2, arg3, arg4, arg5,
		    arg6, arg7, arg8, arg9, arg10);
#endif
 		len = strlen(lbuf);
		if (len > (IRCD_BUFFER_SIZE - 2))
 			lbuf[IRCD_BUFFER_SIZE - 2] = (char) 0;
/**************************** Patched by Flier ******************************/
/**** PATCHED by Flier: SASL, do not trace AUTHENTICATE payloads ****/
                if (strncmp(lbuf, "AUTHENTICATE ", 13))
                    Trace(SZ_TRACE_IO, "--> %d: %s", server, lbuf);
                else
                    Trace(SZ_TRACE_IO, "--> %d: AUTHENTICATE <hidden>", server);
/****************************************************************************/
		strmcat(lbuf, "\n", IRCD_BUFFER_SIZE);
		len = strlen(lbuf);

		if (do_hook(RAW_SEND_LIST, "%s", lbuf))
		{
/**** WebSocket (IRCv3 ws://) support ******************************
			 * Wrap the formatted line (minus the trailing newline,
			 * which ws_send_line() strips defensively) as a single
			 * masked frame; the core does a blocking write-all,
			 * so partial writes are not a concern here.
			 ********************************************************/
			if (server_list[server].ws_mode && server_list[server].ws)
			{
				ws_send_line(server_list[server].ws, lbuf);
			}
			else
/**** Patched by Flier ******************************/
#if defined(HAVE_SSL)
                        if (server_list[server].enable_ssl &&
                            server_list[server].session) {
                            int err;

                            if (!gnutls_transport_get_ptr(server_list[server].session)) {
                                say("SSL write error - ssl socket");
				/* PATCHED: clear the guard flag so we
				 * don't wedge all further server output. */
			    in_send_to_server = 0;
                                return;
                            }
                            err = gnutls_record_send(server_list[server].session,
                                                     lbuf, len);
                        }
                        else
#elif defined(HAVE_OPENSSL)
                        if (server_list[server].enable_ssl) {
                            int err;

                            if (!server_list[server].ssl_fd) {
                                say("SSL write error - ssl socket = 0");
				/* PATCHED: clear the guard flag so we
				 * don't wedge all further server output. */
			    in_send_to_server = 0;
                                return;
                            }
                            err = SSL_write(server_list[server].ssl_fd, lbuf, len);
                        }
                        else
#endif
/****************************************************************************/
			send(des, lbuf, len, 0);
		}
	}
	else if (!in_redirect && !connected_to_server)
/**************************** PATCHED by Flier ******************************/
        {
/****************************************************************************/
		say("You are not connected to a server, use /SERVER to connect.");
/**************************** PATCHED by Flier ******************************/
                inSZNotify = 0;
                inSZLinks = 0;
                inSZFKill = 0;
                inSZTrace = 0;
        }
/****************************************************************************/
	in_send_to_server = 0;
}

#ifdef HAVE_SYS_UN_H
/*
 * Connect to a UNIX domain socket. Only works for servers.
 * submitted by Avalon for use with server 2.7.2 and beyond.
 */
int
connect_to_unix(int port, char *path)
{
	struct	sockaddr_un un;
	int	    sock;

	sock = socket(AF_UNIX, SOCK_STREAM, 0);
	/* PATCHED (static analysis): socket() can fail; using the
	 * -1 return value in connect() is pointless, so bail out early. */
	if (sock < 0)
		return -1;

	un.sun_family = AF_UNIX;
	/* PATCHED (static analysis): sun_path is sized from the
	 * *formatted* name (truncated to 100 chars), so the sockaddr length
	 * must match what snprintf() actually wrote -- strlen(path)+2 can
	 * run past the end of un.sun_path for long paths. */
	if (snprintf(un.sun_path, sizeof un.sun_path, "%-.100s/%-.6d", path, port)
	    >= (int) sizeof(un.sun_path))
	{
		new_close(sock);
		return -1;
	}

 	if (connect(sock, (struct sockaddr *)&un, (int) sizeof(un.sun_family) + strlen(un.sun_path) + 1) == -1)
	{
		new_close(sock);
		return -1;
	}
	return sock;
}
#endif /* HAVE_SYS_UN_H */

/*
 * close_all_server: Used whn creating new screens to close all the open
 * server connections in the child process...
 */
extern	void
close_all_server(void)
{
	int	i;

	for (i = 0; i < number_of_servers; i++)
	{
		if (server_list[i].read != -1)
			new_close(server_list[i].read);
		if (server_list[i].write != -1)
			new_close(server_list[i].write);
	}
}

extern	char	*
create_server_list(void)
{
	int	i;
	char	*value = (char *) 0;
	char	buffer[BIG_BUFFER_SIZE+1];

	*buffer = '\0';
	for (i = 0; i < number_of_servers; i++)
		if (server_list[i].read != -1)
		{
/**************************** Patched by Flier ******************************/
			/*strcat(buffer, get_server_itsname(i));
			strcat(buffer, " ");*/
			strmcat(buffer, get_server_itsname(i), BIG_BUFFER_SIZE);
			strmcat(buffer, " ", BIG_BUFFER_SIZE);
/****************************************************************************/
		}
	malloc_strcpy(&value, buffer);

	return value;
}

static	void
add_to_server_buffer(int server, char *buf)
{
	/* buf already includes the previously saved partial line */
	if (buf && *buf)
		malloc_strcpy(&server_list[server].buffer, buf);
}

void
disconnectcmd(char *command, char *args, char *subargs)
{
	char	*server;
	char	*message;
	int	i;
	int	old_serv;

	if ((server = next_arg(args, &args)) != NULL && server[0] != '*' && server[1] != '\0')
	{
		i = parse_server_index(server);
		if (-1 == i)
		{
			say("No such server!");
			return;
		}
	}
	else
		i = get_window_server(0);
	/*
	 * XXX - this is a major kludge.  i should never equal -1 at
	 * this point.  we only do this because something has gotten
	 * *really* confused at this point.  .mrg.
	 */
	if (i == -1)
	{
		for (i = 0; i < number_of_servers; i++)
		{
			server_list[i].eof = -1;
			server_list[i].connected = 0;
			new_close(server_list[i].read);
			new_close(server_list[i].write);
		}
		goto done;
	}
	if (!args || !*args)
		message = "Disconnecting";
	else
		message = args;
	if (-1 == server_list[i].write)
	{
		say("That server isn't connected!");
		return;
	}
	server = server_list[i].itsname ? server_list[i].itsname :
		server_list[i].name ? server_list[i].name : "unknown?";
	say("Disconnecting from server %s", server);
	old_serv = server_list[i].close_serv;
	close_server(i, message);
	server_list[i].eof = 1;
	if (old_serv != -1 && old_serv != i)
	{
		Window *tmp;
		Win_Trav stuff;

		say("Connection to server %s resumed...", server_list[old_serv].name);
		server_list[i].close_serv = -1;
		server_list[old_serv].flags &= ~(CLOSE_PENDING|CLEAR_PENDING);
		server_list[old_serv].flags |= LOGGED_IN;
		server_list[old_serv].connected = 1;
		stuff.flag = 1;
		while ((tmp = window_traverse(&stuff)))
			if (tmp->server == i)
			{
				window_set_server(tmp->refnum, old_serv, WIN_ALL);
				break;
			}
	}
done:
	clean_whois_queue();
	window_check_servers();
	if (!connected_to_server)
		say("You are not connected to a server. Use /SERVER to connect.");
}

int
find_server_group(char *group, int add)
{
	static	int	next = 1;
	SGroup *g = (SGroup *) find_in_list((List **) &server_group_list, group, 0);

	if (g)
		goto end;

	if (!add)
		return 0;

	g = (SGroup *) new_malloc(sizeof(SGroup));
	g->name = (char *) 0;
	malloc_strcpy(&g->name, group);
	g->number = next++;
	add_to_list((List **) &server_group_list, (List *) g);
end:
	return g->number;
}

char	*
find_server_group_name(int number)
{
	SGroup *g = server_group_list;

	for (; g; g = g->next)
		if (g->number == number)
			return g->name;
	return empty_string;
}

/* Report the TLS parameters negotiated for a server connection, so that
 * /SZINFO can tell the user whether the connection is protected by
 * post-quantum key exchange.  Prints one or more lines via say().
 * Does nothing meaningful when the server is not an SSL connection. */
void ScrollZInfoSSL(int server)
{
#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)
    if (!CheckServer(server))
        return;	/* not connected: /SZINFO shows no connection lines */
    if (!server_list[server].enable_ssl)
    {
        say("SSL: not in use for this connection");
        return;
    }
#if defined(HAVE_SSL)
    if (!server_list[server].session)
    {
        say("SSL: enabled but no active TLS session");
        return;
    }
    {
        const char *grp = gnutls_group_get_name(
                              gnutls_group_get(server_list[server].session));
        const char *cs = gnutls_ciphersuite_get(server_list[server].session);
        int pq = grp && (strstr(grp, "MLKEM") || strstr(grp, "ML-KEM"));

        say("SSL: %s, cipher suite %s",
            gnutls_protocol_get_name(
                gnutls_protocol_get_version(server_list[server].session)),
            cs ? cs : "?");
        say("SSL: key exchange group %s - %s", grp ? grp : "?",
            pq ? "post-quantum hybrid (ML-KEM)"
               : "classical (no post-quantum key exchange)");
        say_peer_cert_chain(server_list[server].session,
                            server_list[server].name);
    }
#elif defined(HAVE_OPENSSL)
    if (!server_list[server].ssl_fd)
    {
        say("SSL: enabled but no active TLS session");
        return;
    }
    {
        const char *grp = NULL;
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
        int gnid = SSL_get_negotiated_group(server_list[server].ssl_fd);
        if (gnid)
            grp = SSL_group_to_name(server_list[server].ssl_fd, gnid);
#endif
        say("SSL: %s, cipher suite %s",
            SSL_get_version(server_list[server].ssl_fd),
            SSL_get_cipher(server_list[server].ssl_fd));
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
        say("SSL: key exchange group %s - %s", grp ? grp : "?",
            grp && (strstr(grp, "MLKEM") || strstr(grp, "ML-KEM"))
                ? "post-quantum hybrid (ML-KEM)"
                : "classical (no post-quantum key exchange)");
#endif
        say_peer_cert_chain(server_list[server].ssl_fd,
                            server_list[server].name);
    }
#endif
#endif
}
