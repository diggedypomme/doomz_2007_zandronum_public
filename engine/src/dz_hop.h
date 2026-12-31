// DirectHop01 prototype: direct zone-to-zone client transfer with single-use tickets.
// Isolated experiment, not for the shared build. See DirectHop01/docs/ENGINE_PATH.md.
#ifndef __DZ_HOP_H__
#define __DZ_HOP_H__

#include "doomtype.h"
#include "networkshared.h"
#include "zstring.h"

// Server side.
bool		DZHOP_ServerEnabled( void );
bool		DZHOP_ServerClaim( unsigned int client, const FString &ticket, const NETADDRESS_s &from, FString &reason );
bool		DZHOP_ServerShouldRetry( const FString &reason );	// refused only because a database was busy
void		DZHOP_ServerSpawned( unsigned int client );
void		DZHOP_ServerDisconnect( unsigned int client );
void		DZHOP_ServerTick( void );

// Client side.
void		DZHOP_ClientReceive( const FString &destination, const FString &ticket, const FString &fallback );
const char	*DZHOP_ClientTicket( void );		// ticket to append to the next connect packet, or NULL
void		DZHOP_ClientOnConnectError( void );
void		DZHOP_ClientCancel( void );
void		DZHOP_ClientTick( void );

long long	DZHOP_NowMs( void );

#endif
