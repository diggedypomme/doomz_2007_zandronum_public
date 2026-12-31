// DirectHop01 prototype: direct zone-to-zone client transfer with single-use tickets.
//
// Server: when dz_ledger names a ledger database, every connection must present a ticket.
// The ticket is claimed atomically in the ledger before the client is marked connected,
// i.e. before any player body exists. The claimed identity is published to ACS through the
// zone database namespace "dzslot:<n>". "dz_hop <slot> <transfer>" sends the pending ticket
// for that transfer to that one client and wipes the plaintext from the ledger outbox.
//
// Client: DzHop arrives from the current server with a destination id, never an address.
// The id is resolved through dz_directory, which only the local launcher sets. The client
// reconnects through the normal connect path with the ticket appended to the connect packet,
// and falls back once to its source with the fallback ticket. It never loops.
//
// Tickets and fallbacks are never printed. Only ids, reasons and wall-clock times are logged.

#include <chrono>
#include <sqlite3.h>
#include <openssl/sha.h>

#include "dz_hop.h"
#include "c_cvars.h"
#include "c_dispatch.h"
#include "cl_demo.h"
#include "cl_main.h"
#include "d_player.h"
#include "doomstat.h"
#include "g_game.h"
#include "network.h"
#include "p_acs.h"
#include "sv_commands.h"
#include "sv_main.h"
#include "za_database.h"
#include "version.h"

CVAR( String, dz_ledger, "", CVAR_NOSETBYACS )		// server: ledger path; empty = feature off
CVAR( String, dz_zone, "", CVAR_NOSETBYACS )		// server: this zone's id
CVAR( String, dz_directory, "", CVAR_NOSETBYACS )	// client: "id=host:port;id=host:port", set by the launcher only
CVAR( Int, dz_hoptimeout, 5000, CVAR_NOSETBYACS )	// client: ms for the destination to answer before falling back
CVAR( Int, dz_loadtimeout, 60000, CVAR_NOSETBYACS )	// client: ms to load the map and get the snapshot once it has answered

long long DZHOP_NowMs( void )
{
	using namespace std::chrono;
	return duration_cast<milliseconds>( system_clock::now( ).time_since_epoch( )).count( );
}

static FString dzhop_Sha256( const FString &text )
{
	unsigned char digest[SHA256_DIGEST_LENGTH];
	SHA256( reinterpret_cast<const unsigned char *>( text.GetChars( )), text.Len( ), digest );
	FString out;
	for ( int i = 0; i < SHA256_DIGEST_LENGTH; i++ )
		out.AppendFormat( "%02x", digest[i] );
	return out;
}

static bool dzhop_IsHex( const FString &text, unsigned minLen, unsigned maxLen )
{
	if (( text.Len( ) < minLen ) || ( text.Len( ) > maxLen ))
		return false;
	for ( unsigned i = 0; i < text.Len( ); i++ )
	{
		const char c = text[i];
		if ( !(( c >= '0' && c <= '9' ) || ( c >= 'a' && c <= 'f' )))
			return false;
	}
	return true;
}

static bool dzhop_IsId( const FString &text )
{
	if (( text.Len( ) < 1 ) || ( text.Len( ) > 32 ))
		return false;
	for ( unsigned i = 0; i < text.Len( ); i++ )
	{
		const char c = text[i];
		if ( !(( c >= '0' && c <= '9' ) || ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || c == '_' || c == '-' ))
			return false;
	}
	return true;
}

//*****************************************************************************
//	Server

struct DzSlot
{
	FString playerId;
	FString transferId;
	FString kind;
	FString hash;		// of the claimed ticket, until the player has spawned
};
static DzSlot g_DzSlots[MAXPLAYERS];
static bool g_DzUncleared[MAXPLAYERS];		// the zone database still names a player who has left this slot
static bool g_DzCleared = false;			// entries left by an earlier run of this server are gone
static TArray<FString> g_DzSpent;			// tickets to mark as spent in the ledger
static sqlite3 *g_DzLedger = NULL;
static FString g_DzLedgerPath;

bool DZHOP_ServerEnabled( void )
{
	return ( NETWORK_GetState( ) == NETSTATE_SERVER ) && ( strlen( dz_ledger ) > 0 );
}

static sqlite3 *dzhop_Ledger( void )
{
	if ( g_DzLedger && g_DzLedgerPath.Compare( dz_ledger ) == 0 )
		return g_DzLedger;
	if ( g_DzLedger )
		sqlite3_close( g_DzLedger );
	g_DzLedger = NULL;
	g_DzLedgerPath = dz_ledger.GetGenericRep( CVAR_String ).String;
	if ( sqlite3_open_v2( g_DzLedgerPath.GetChars( ), &g_DzLedger, SQLITE_OPEN_READWRITE, NULL ) != SQLITE_OK )
	{
		Printf( "DZHOP ledger open failed: %s\n", g_DzLedger ? sqlite3_errmsg( g_DzLedger ) : "?" );
		if ( g_DzLedger )
			sqlite3_close( g_DzLedger );
		g_DzLedger = NULL;
		return NULL;
	}
	// Writers are the coordinator and the zone servers; keep any wait inside one tic.
	sqlite3_busy_timeout( g_DzLedger, 20 );
	return g_DzLedger;
}

static bool dzhop_Exec( sqlite3 *db, const char *sql )
{
	return sqlite3_exec( db, sql, NULL, NULL, NULL ) == SQLITE_OK;
}

// Scripts read a slot's identity from the zone database. The three values are written together or not
// at all, so a slot can never show one player's ticket with another player's id.
static bool dzhop_Publish( unsigned int client, const char *playerId, const char *transferId, const char *kind )
{
	if ( DATABASE_IsAvailable( ) == false )
		return true;
	static const char *const names[] = { "player_id", "transfer_id", "kind" };
	const char *const values[] = { playerId, transferId, kind };
	FString ns;
	ns.Format( "dzslot:%u", client );
	return DATABASE_SetEntries( ns.GetChars( ), names, values, 3 );
}

static void dzhop_ClearSlot( unsigned int client )
{
	g_DzUncleared[client] = ( dzhop_Publish( client, "", "", "gone" ) == false );
}

// After a crash or restart the zone database can still name the players of the last run.
static bool dzhop_ClearLastRun( void )
{
	if (( g_DzCleared == false ) && DATABASE_IsAvailable( ))
		g_DzCleared = DATABASE_DeleteNamespaces( "dzslot:*" );
	return g_DzCleared || ( DATABASE_IsAvailable( ) == false );
}

static void dzhop_MarkSpent( sqlite3 *db )
{
	while ( g_DzSpent.Size( ) > 0 )
	{
		sqlite3_stmt *up = NULL;
		if ( sqlite3_prepare_v2( db, "UPDATE tickets SET state='spent' WHERE hash=? AND state='claimed'", -1, &up, NULL ) != SQLITE_OK )
			return;
		sqlite3_bind_text( up, 1, g_DzSpent[0].GetChars( ), -1, SQLITE_TRANSIENT );
		const bool done = sqlite3_step( up ) == SQLITE_DONE;
		sqlite3_finalize( up );
		if ( done == false )
			return;		// busy: the next server tick tries again
		g_DzSpent.Delete( 0 );
	}
}

// Failed claims per IP (port ignored): more than DZ_FAILS_PER_WINDOW inside DZ_FAIL_WINDOW_MS
// hands the address to the engine's own ten-second ignore list.
enum { DZ_FAILS_PER_WINDOW = 8, DZ_FAIL_WINDOW_MS = 10000, DZ_FAIL_TRACK = 32 };
static struct { NETADDRESS_s address; long long start; int count; } g_DzFails[DZ_FAIL_TRACK];

static void dzhop_NoteFailure( const NETADDRESS_s &from, long long now )
{
	int slot = -1, oldest = 0;
	for ( int i = 0; i < DZ_FAIL_TRACK; i++ )
	{
		if ( g_DzFails[i].count && g_DzFails[i].address.CompareNoPort( from ))
			slot = i;
		if ( g_DzFails[i].start < g_DzFails[oldest].start )
			oldest = i;
	}
	if (( slot < 0 ) || ( now - g_DzFails[slot].start > DZ_FAIL_WINDOW_MS ))
	{
		if ( slot < 0 )
			slot = oldest;
		g_DzFails[slot].address = from;
		g_DzFails[slot].start = now;
		g_DzFails[slot].count = 0;
	}
	if ( ++g_DzFails[slot].count > DZ_FAILS_PER_WINDOW )
	{
		Printf( "DZHOP throttle t=%lld: too many failed tickets from one address\n", now );
		SERVER_IgnoreIP( from );
		g_DzFails[slot].count = 0;
	}
}

static bool dzhop_Claim( unsigned int client, const FString &ticket, const NETADDRESS_s &from, FString &reason );

bool DZHOP_ServerClaim( unsigned int client, const FString &ticket, const NETADDRESS_s &from, FString &reason )
{
	const bool ok = dzhop_Claim( client, ticket, from, reason );
	// Only a bad ticket counts against the address, not trouble with a database on this side.
	if (( ok == false ) && ( DZHOP_ServerShouldRetry( reason ) == false ) && ( reason.Compare( "ledger_unavailable" ) != 0 ))
		dzhop_NoteFailure( from, DZHOP_NowMs( ));
	return ok;
}

bool DZHOP_ServerShouldRetry( const FString &reason )
{
	return ( reason.Compare( "ledger_busy" ) == 0 ) || ( reason.Compare( "identity_busy" ) == 0 );
}

// A claimed ticket may be repeated by its own address while that player is still on the way in.
enum { DZ_REPEAT_MS = 120000 };

static bool dzhop_Claim( unsigned int client, const FString &ticket, const NETADDRESS_s &from, FString &reason )
{
	g_DzSlots[client] = DzSlot( );
	if ( dzhop_IsHex( ticket, 32, 128 ) == false )
	{
		reason = ticket.IsEmpty( ) ? "no_ticket" : "malformed";
		return false;
	}
	sqlite3 *db = dzhop_Ledger( );
	if ( db == NULL )
	{
		reason = "ledger_unavailable";
		return false;
	}

	const FString hash = dzhop_Sha256( ticket );
	const long long now = DZHOP_NowMs( );
	const FString fromText = from.ToString( );
	FString transferId, playerId, kind, zone, state, claimAddr, transferState;
	long long expires = 0, claimed = 0;
	bool ok = false;

	if ( dzhop_ClearLastRun( ) == false )
	{
		reason = "identity_busy";
		return false;
	}
	if ( dzhop_Exec( db, "BEGIN IMMEDIATE" ) == false )
	{
		reason = "ledger_busy";
		return false;
	}

	sqlite3_stmt *st = NULL;
	if ( sqlite3_prepare_v2( db, "SELECT transfer_id, player_id, kind, zone, state, IFNULL(claim_addr,''), expires_ms, IFNULL(claim_ms,0), "
		"IFNULL((SELECT t.state FROM transfers t WHERE t.id=tickets.transfer_id),'') FROM tickets WHERE hash=?", -1, &st, NULL ) == SQLITE_OK )
	{
		sqlite3_bind_text( st, 1, hash.GetChars( ), -1, SQLITE_TRANSIENT );
		if ( sqlite3_step( st ) == SQLITE_ROW )
		{
			transferId = reinterpret_cast<const char *>( sqlite3_column_text( st, 0 ));
			playerId = reinterpret_cast<const char *>( sqlite3_column_text( st, 1 ));
			kind = reinterpret_cast<const char *>( sqlite3_column_text( st, 2 ));
			zone = reinterpret_cast<const char *>( sqlite3_column_text( st, 3 ));
			state = reinterpret_cast<const char *>( sqlite3_column_text( st, 4 ));
			claimAddr = reinterpret_cast<const char *>( sqlite3_column_text( st, 5 ));
			expires = sqlite3_column_int64( st, 6 );
			claimed = sqlite3_column_int64( st, 7 );
			transferState = reinterpret_cast<const char *>( sqlite3_column_text( st, 8 ));
			ok = true;
		}
	}
	sqlite3_finalize( st );

	if ( ok == false )
		reason = "unknown";
	else if ( zone.Compare( dz_zone ) != 0 )
		reason = "wrong_zone", ok = false;
	else if ( state.Compare( "claimed" ) == 0 )
	{
		// The client resends its connect packet every three seconds until it hears back.
		// The same address may repeat its own claim until its player has spawned; anything else is a replay.
		bool spent = false;
		for ( unsigned int i = 0; i < g_DzSpent.Size( ); i++ )
			spent |= ( g_DzSpent[i].Compare( hash ) == 0 );
		if (( claimAddr.Compare( fromText ) != 0 ) || spent || ( transferState.Compare( "claimed" ) != 0 ) || ( now - claimed > DZ_REPEAT_MS ))
			reason = "replayed", ok = false;
	}
	else if ( state.Compare( "spent" ) == 0 )
		reason = "replayed", ok = false;
	else if ( state.Compare( "issued" ) != 0 )
		reason = "revoked", ok = false;
	else if ( expires <= now )
		reason = "expired", ok = false;
	else
	{
		// Every ticket belongs to one transfer row (join, hop or fallback). Hop and fallback
		// share a row, so only one of them may ever win.
		{
			sqlite3_stmt *up = NULL;
			sqlite3_prepare_v2( db, "UPDATE transfers SET state='claimed', claimed_zone=?, claimed_kind=?, claimed_ms=? WHERE id=? AND state='issued'", -1, &up, NULL );
			sqlite3_bind_text( up, 1, dz_zone.GetGenericRep( CVAR_String ).String, -1, SQLITE_TRANSIENT );
			sqlite3_bind_text( up, 2, kind.GetChars( ), -1, SQLITE_TRANSIENT );
			sqlite3_bind_int64( up, 3, now );
			sqlite3_bind_text( up, 4, transferId.GetChars( ), -1, SQLITE_TRANSIENT );
			if (( sqlite3_step( up ) != SQLITE_DONE ) || ( sqlite3_changes( db ) != 1 ))
				reason = "transfer_closed", ok = false;
			sqlite3_finalize( up );
		}
		if ( ok )
		{
			sqlite3_stmt *up = NULL;
			sqlite3_prepare_v2( db, "UPDATE tickets SET state='claimed', claim_addr=?, claim_ms=? WHERE hash=? AND state='issued'", -1, &up, NULL );
			sqlite3_bind_text( up, 1, fromText.GetChars( ), -1, SQLITE_TRANSIENT );
			sqlite3_bind_int64( up, 2, now );
			sqlite3_bind_text( up, 3, hash.GetChars( ), -1, SQLITE_TRANSIENT );
			if (( sqlite3_step( up ) != SQLITE_DONE ) || ( sqlite3_changes( db ) != 1 ))
				reason = "race", ok = false;
			sqlite3_finalize( up );
		}
	}

	// The identity goes to the scripts before the ticket is used up: if it can't be written, the ticket stays good.
	bool published = false;
	if ( ok )
	{
		published = dzhop_Publish( client, playerId.GetChars( ), transferId.GetChars( ), kind.GetChars( ));
		if ( published == false )
			reason = "identity_busy", ok = false;
	}
	if ( ok )
		ok = dzhop_Exec( db, "COMMIT" );
	if ( ok == false )
	{
		dzhop_Exec( db, "ROLLBACK" );
		if ( published )
			dzhop_ClearSlot( client );
		if ( reason.IsEmpty( ))
			reason = "ledger_error";
		return false;
	}
	g_DzUncleared[client] = false;

	g_DzSlots[client].playerId = playerId;
	g_DzSlots[client].transferId = transferId;
	g_DzSlots[client].kind = kind;
	g_DzSlots[client].hash = hash;
	Printf( "DZHOP claim t=%lld slot=%u kind=%s transfer=%s player=%s\n", now, client, kind.GetChars( ), transferId.GetChars( ), playerId.GetChars( ));
	return true;
}

void DZHOP_ServerSpawned( unsigned int client )
{
	if (( client >= MAXPLAYERS ) || g_DzSlots[client].hash.IsEmpty( ))
		return;
	g_DzSpent.Push( g_DzSlots[client].hash );
	g_DzSlots[client].hash = "";
	sqlite3 *db = dzhop_Ledger( );
	if ( db != NULL )
		dzhop_MarkSpent( db );
}

void DZHOP_ServerDisconnect( unsigned int client )
{
	if (( client >= MAXPLAYERS ) || g_DzSlots[client].playerId.IsEmpty( ))
		return;
	Printf( "DZHOP left t=%lld slot=%u player=%s\n", DZHOP_NowMs( ), client, g_DzSlots[client].playerId.GetChars( ));
	g_DzSlots[client] = DzSlot( );
	dzhop_ClearSlot( client );
}

// Liveness, build and asset checksum for the coordinator. Runs from the server loop, not from ACS:
// an empty server skips P_Ticker (g_game.cpp), so ACS cannot report for an empty zone.
void DZHOP_ServerTick( void )
{
	static long long last = 0;
	const long long now = DZHOP_NowMs( );
	if (( DZHOP_ServerEnabled( ) == false ) || ( now - last < 500 ))
		return;
	last = now;
	// Finish anything a busy database held up.
	if ( dzhop_ClearLastRun( ))
	{
		for ( unsigned int i = 0; i < MAXPLAYERS; i++ )
			if ( g_DzUncleared[i] )
				dzhop_ClearSlot( i );
	}
	sqlite3 *db = dzhop_Ledger( );
	if ( db == NULL )
		return;
	dzhop_MarkSpent( db );
	FString build;
	build.Format( "%s/%s/%d", DOTVERSIONSTR, GetVersionStringRev( ), static_cast<int>( NETGAMEVERSION ));
	sqlite3_stmt *st = NULL;
	if ( sqlite3_prepare_v2( db, "INSERT INTO zones (id, alive_ms, build, assets, players) VALUES (?,?,?,?,?) "
		"ON CONFLICT(id) DO UPDATE SET alive_ms=excluded.alive_ms, build=excluded.build, assets=excluded.assets, players=excluded.players", -1, &st, NULL ) != SQLITE_OK )
		return;
	sqlite3_bind_text( st, 1, dz_zone.GetGenericRep( CVAR_String ).String, -1, SQLITE_TRANSIENT );
	sqlite3_bind_int64( st, 2, now );
	sqlite3_bind_text( st, 3, build.GetChars( ), -1, SQLITE_TRANSIENT );
	sqlite3_bind_text( st, 4, g_lumpsAuthenticationChecksum.GetChars( ), -1, SQLITE_TRANSIENT );
	sqlite3_bind_int( st, 5, static_cast<int>( SERVER_CalcNumConnectedClients( )));
	sqlite3_step( st );
	sqlite3_finalize( st );
}

// dz_hop <slot> <transfer_id>: sends one pending ticket to one client. No secret is on the command line.
CCMD( dz_hop )
{
	if (( NETWORK_GetState( ) != NETSTATE_SERVER ) || ( argv.argc( ) < 3 ) || ( DZHOP_ServerEnabled( ) == false ))
		return;
	const int slot = atoi( argv[1] );
	const FString transferId = argv[2];
	if (( slot < 0 ) || ( slot >= MAXPLAYERS ) || ( playeringame[slot] == false ) || g_DzSlots[slot].playerId.IsEmpty( ))
	{
		Printf( "DZHOP send refused: slot %d has no claimed player\n", slot );
		return;
	}
	sqlite3 *db = dzhop_Ledger( );
	if ( db == NULL )
		return;

	FString playerId, dest, ticket, fallback;
	bool found = false;
	sqlite3_stmt *st = NULL;
	sqlite3_prepare_v2( db, "SELECT player_id, dest_zone, ticket, fallback FROM hop_outbox WHERE transfer_id=? AND src_zone=? AND ticket<>''", -1, &st, NULL );
	sqlite3_bind_text( st, 1, transferId.GetChars( ), -1, SQLITE_TRANSIENT );
	sqlite3_bind_text( st, 2, dz_zone.GetGenericRep( CVAR_String ).String, -1, SQLITE_TRANSIENT );
	if ( sqlite3_step( st ) == SQLITE_ROW )
	{
		playerId = reinterpret_cast<const char *>( sqlite3_column_text( st, 0 ));
		dest = reinterpret_cast<const char *>( sqlite3_column_text( st, 1 ));
		ticket = reinterpret_cast<const char *>( sqlite3_column_text( st, 2 ));
		fallback = reinterpret_cast<const char *>( sqlite3_column_text( st, 3 ));
		found = true;
	}
	sqlite3_finalize( st );
	if ( found == false )
	{
		Printf( "DZHOP send refused: no pending ticket for transfer %s\n", transferId.GetChars( ));
		return;
	}
	if ( playerId.Compare( g_DzSlots[slot].playerId ) != 0 )
	{
		Printf( "DZHOP send refused: transfer %s is not for slot %d\n", transferId.GetChars( ), slot );
		return;
	}

	SERVERCOMMANDS_DzHop( slot, dest.GetChars( ), ticket.GetChars( ), fallback.GetChars( ));

	sqlite3_stmt *up = NULL;
	sqlite3_prepare_v2( db, "UPDATE hop_outbox SET ticket='', fallback='', sent_ms=? WHERE transfer_id=?", -1, &up, NULL );
	sqlite3_bind_int64( up, 1, DZHOP_NowMs( ));
	sqlite3_bind_text( up, 2, transferId.GetChars( ), -1, SQLITE_TRANSIENT );
	sqlite3_step( up );
	sqlite3_finalize( up );
	Printf( "DZHOP send t=%lld slot=%d transfer=%s dest=%s\n", DZHOP_NowMs( ), slot, transferId.GetChars( ), dest.GetChars( ));
}

// dz_mark <label...>: wall-clock marker for timing, used by ACS on the server and by tests.
CCMD( dz_mark )
{
	FString label;
	for ( int i = 1; i < argv.argc( ); i++ )
		label.AppendFormat( "%s%s", i > 1 ? " " : "", argv[i] );
	Printf( "DZMARK t=%lld %s\n", DZHOP_NowMs( ), label.GetChars( ));
}

//*****************************************************************************
//	Client

enum DzPhase { DZ_IDLE, DZ_PENDING, DZ_CONNECTING, DZ_ARRIVING };
static struct
{
	DzPhase phase;
	FString destId;
	FString ticket;
	FString fallback;
	FString sendTicket;
	NETADDRESS_s dest;
	NETADDRESS_s source;
	NETADDRESS_s target;
	long long t0;
	long long tConnect;
	bool toSource;
	bool error;
	bool accepted;		// the server answered, so it has claimed the ticket and owns the player
	bool retried;		// one more try at the same server after a failed load
} g_DzHop;

static void dzhop_ClearSecrets( void )
{
	g_DzHop.ticket = "";
	g_DzHop.fallback = "";
	g_DzHop.sendTicket = "";
}

static bool dzhop_Resolve( const FString &id, NETADDRESS_s &out )
{
	FString dir = dz_directory.GetGenericRep( CVAR_String ).String;
	long start = 0;
	while ( start < static_cast<long>( dir.Len( )))
	{
		long end = dir.IndexOf( ';', start );
		if ( end < 0 )
			end = dir.Len( );
		FString entry = dir.Mid( start, end - start );
		const long eq = entry.IndexOf( '=' );
		if (( eq > 0 ) && ( entry.Left( eq ).Compare( id ) == 0 ))
			return out.LoadFromString( entry.Mid( eq + 1 ).GetChars( )) && out.IsSet( );
		start = end + 1;
	}
	return false;
}

const char *DZHOP_ClientTicket( void )
{
	if (( g_DzHop.phase == DZ_CONNECTING ) && g_DzHop.sendTicket.IsNotEmpty( ))
		return g_DzHop.sendTicket.GetChars( );
	return NULL;
}

static void dzhop_Connect( const NETADDRESS_s &address, const FString &ticket, bool toSource )
{
	g_DzHop.sendTicket = ticket;
	g_DzHop.target = address;
	g_DzHop.toSource = toSource;
	g_DzHop.error = false;
	g_DzHop.accepted = false;
	g_DzHop.tConnect = DZHOP_NowMs( );
	g_DzHop.phase = DZ_CONNECTING;
	Printf( "DZHOP connect t=%lld to=%s\n", g_DzHop.tConnect, toSource ? "source" : g_DzHop.destId.GetChars( ));
	CLIENT_DzConnect( address );
}

void DZHOP_ClientReceive( const FString &destination, const FString &ticket, const FString &fallback )
{
	// A demo holds the packets of the recorded game; watching one must not connect anywhere.
	if ( CLIENTDEMO_IsPlaying( ))
		return;
	const long long now = DZHOP_NowMs( );
	if ( g_DzHop.phase != DZ_IDLE )
	{
		Printf( "DZHOP refused t=%lld reason=busy\n", now );
		return;
	}
	if ( CLIENT_GetConnectionState( ) != CTS_ACTIVE )
	{
		Printf( "DZHOP refused t=%lld reason=not_active\n", now );
		return;
	}
	if ( dzhop_IsId( destination ) == false )
	{
		// Raw addresses ("host:port") never pass: destinations are directory ids only.
		Printf( "DZHOP refused t=%lld reason=malformed_destination\n", now );
		return;
	}
	NETADDRESS_s dest;
	if ( dzhop_Resolve( destination, dest ) == false )
	{
		Printf( "DZHOP refused t=%lld reason=untrusted_destination dest=%s\n", now, destination.GetChars( ));
		return;
	}
	if (( dzhop_IsHex( ticket, 32, 128 ) == false ) || ( fallback.IsNotEmpty( ) && dzhop_IsHex( fallback, 32, 128 ) == false ))
	{
		Printf( "DZHOP refused t=%lld reason=malformed_ticket\n", now );
		return;
	}
	g_DzHop.destId = destination;
	g_DzHop.ticket = ticket;
	g_DzHop.fallback = fallback;
	g_DzHop.retried = false;
	g_DzHop.dest = dest;
	g_DzHop.source = CLIENT_GetServerAddress( );
	g_DzHop.t0 = now;
	g_DzHop.phase = DZ_PENDING;		// reconnect from the tic loop, not from inside packet parsing
	Printf( "DZHOP recv t=%lld dest=%s\n", now, destination.GetChars( ));
}

void DZHOP_ClientOnConnectError( void )
{
	if ( g_DzHop.phase != DZ_CONNECTING )
		return;
	g_DzHop.error = true;
	if ( CLIENT_GetConnectionState( ) > CTS_ATTEMPTINGCONNECTION )
		g_DzHop.accepted = true;
}

// The player left by hand: forget the transfer instead of reconnecting later.
void DZHOP_ClientCancel( void )
{
	if ( g_DzHop.phase == DZ_IDLE )
		return;
	Printf( "DZHOP abandoned t=%lld reason=user_disconnect\n", DZHOP_NowMs( ));
	dzhop_ClearSecrets( );
	g_DzHop.phase = DZ_IDLE;
}

void DZHOP_ClientTick( void )
{
	if ( NETWORK_GetState( ) == NETSTATE_SERVER )
		return;
	const long long now = DZHOP_NowMs( );
	// A new single-player game or a demo was started in the meantime.
	if (( g_DzHop.phase != DZ_IDLE ) && ( CLIENTDEMO_IsPlaying( ) || (( NETWORK_GetState( ) != NETSTATE_CLIENT ) && ( g_DzHop.error == false ) && ( gamestate == GS_LEVEL ))))
	{
		DZHOP_ClientCancel( );
		return;
	}
	if (( g_DzHop.phase == DZ_CONNECTING ) && ( g_DzHop.accepted == false ) && ( NETWORK_GetState( ) == NETSTATE_CLIENT )
		&& ( CLIENT_GetConnectionState( ) > CTS_ATTEMPTINGCONNECTION ) && CLIENT_GetServerAddress( ).Compare( g_DzHop.target ))
	{
		// From here on the map loads, which may take long. The fallback shares this ticket's transfer, so it is void.
		g_DzHop.accepted = true;
		g_DzHop.fallback = "";
		g_DzHop.tConnect = now;
		Printf( "DZHOP accepted t=%lld to=%s\n", now, g_DzHop.toSource ? "source" : g_DzHop.destId.GetChars( ));
	}
	switch ( g_DzHop.phase )
	{
	case DZ_IDLE:
		break;
	case DZ_PENDING:
		dzhop_Connect( g_DzHop.dest, g_DzHop.ticket, false );
		break;
	case DZ_CONNECTING:
		if ( CLIENT_GetConnectionState( ) == CTS_ACTIVE )
		{
			Printf( "DZHOP active t=%lld to=%s connect_ms=%lld\n", now, g_DzHop.toSource ? "source" : g_DzHop.destId.GetChars( ), now - g_DzHop.tConnect );
			dzhop_ClearSecrets( );
			g_DzHop.tConnect = now;
			g_DzHop.phase = DZ_ARRIVING;
		}
		else if (( NETWORK_GetState( ) == NETSTATE_CLIENT ) && ( CLIENT_GetServerAddress( ).Compare( g_DzHop.target ) == false ))
		{
			Printf( "DZHOP abandoned t=%lld reason=user_connect\n", now );
			dzhop_ClearSecrets( );
			g_DzHop.phase = DZ_IDLE;
		}
		else if ( g_DzHop.error || ( now - g_DzHop.tConnect > ( g_DzHop.accepted ? *dz_loadtimeout : *dz_hoptimeout )))
		{
			const char *why = g_DzHop.error ? "rejected" : "timeout";
			if ( g_DzHop.accepted && ( g_DzHop.error == false ) && ( g_DzHop.retried == false ))
			{
				// This server owns the player now, so try it once more rather than the source.
				Printf( "DZHOP retry t=%lld reason=load_timeout\n", now );
				g_DzHop.retried = true;
				const FString again = g_DzHop.sendTicket;
				dzhop_Connect( g_DzHop.target, again, g_DzHop.toSource );
			}
			else if (( g_DzHop.accepted == false ) && ( g_DzHop.toSource == false ) && g_DzHop.fallback.IsNotEmpty( ) && g_DzHop.source.IsSet( ))
			{
				Printf( "DZHOP fallback t=%lld reason=%s\n", now, why );
				const FString fb = g_DzHop.fallback;
				g_DzHop.fallback = "";
				dzhop_Connect( g_DzHop.source, fb, true );
			}
			else
			{
				// One fallback at most: stop here rather than loop between servers.
				Printf( "DZHOP failed t=%lld reason=%s\n", now, why );
				dzhop_ClearSecrets( );
				g_DzHop.phase = DZ_IDLE;
				if ( NETWORK_GetState( ) == NETSTATE_CLIENT )
					CLIENT_QuitNetworkGame( "Zone transfer failed." );
			}
		}
		break;
	case DZ_ARRIVING:
		if (( CLIENT_GetConnectionState( ) == CTS_ACTIVE ) && ( gamestate == GS_LEVEL ) && players[consoleplayer].mo
			&& (( players[consoleplayer].cheats & ( CF_FROZEN | CF_TOTALLYFROZEN )) == 0 ))
		{
			Printf( "DZHOP control t=%lld to=%s total_ms=%lld\n", now, g_DzHop.toSource ? "source" : g_DzHop.destId.GetChars( ), now - g_DzHop.t0 );
			g_DzHop.phase = DZ_IDLE;
		}
		else if ( now - g_DzHop.tConnect > 30000 )
		{
			Printf( "DZHOP control_timeout t=%lld\n", now );
			g_DzHop.phase = DZ_IDLE;
		}
		break;
	}
}

// dz_connectticket <destination id> <ticket>: world join (and test replay) through the directory.
// Typed or exec'd locally only; refused from ACS like connect itself.
CCMD( dz_connectticket )
{
	if ( ACS_IsCalledFromConsoleCommand( ) || ( NETWORK_GetState( ) == NETSTATE_SERVER ) || ( argv.argc( ) < 3 ))
		return;
	NETADDRESS_s dest;
	if (( dzhop_IsId( argv[1] ) == false ) || ( dzhop_Resolve( argv[1], dest ) == false ))
	{
		Printf( "DZHOP refused t=%lld reason=untrusted_destination dest=%s\n", DZHOP_NowMs( ), argv[1] );
		return;
	}
	g_DzHop.destId = argv[1];
	g_DzHop.fallback = "";
	g_DzHop.retried = false;
	g_DzHop.dest = dest;
	g_DzHop.source = NETADDRESS_s( );
	g_DzHop.t0 = DZHOP_NowMs( );
	dzhop_Connect( dest, argv[2], false );
}
