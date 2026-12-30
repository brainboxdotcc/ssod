![Artwork](https://github.com/brainboxdotcc/ssod/blob/main/resource/app_encyclopaedia.jpg)

# The Seven Spells of Destruction

The Seven Spells of Destruction is a multiplayer open world role playing game played through Discord, based on the earlier web-based version of the game.

## About this repository

This repository contains the C++ game engine and Discord bot. It is **not a standalone, self-hostable distribution of Seven Spells**, nor is it intended to be one. The engine is one component of the live game, alongside the separate Laravel administration website (`admin.ssod.org`), the MySQL database, game content and application-specific resources. Trying to run this repository alone is rather like trying to run a train without a driver's cab.

The administration application manages the database schema, stored procedures and generated sprite emoji definitions. Compiling the engine alone does not provision a working game. Access to the administration application, its migrations and the appropriate game data and configuration is required.

### Timeline of the game's development

* __1993__: This game was created by me at age 13 as a 1480 paragraph novel, similar in inspiration to "[Fighting Fantasy](https://en.wikipedia.org/wiki/Fighting_Fantasy)" books by Steve Jackson and Ian Livingstone.
* __1996__: The game book was typed up into [inter-word](https://en.wikipedia.org/wiki/Wordwise#InterWord) on BBC Master 128 Computer
* __2000__: The game book content was transcribed into Microsoft Word 98
* __2001__: Word 98 content converted to a web based game, completely single player. C++ backend.
* __2003__: Multiplayer features added to the game. [ssod.org](https://ssod.org) domain name registered. Peak player count in 2005 was 1500 concurrent players.
* __2014__: Start of development of a 3D single player Seven Spells game in Unreal Engine 4
* __2020__: Unreal Engine 4 game abandoned due to lack of resources to adapt the content to a fully open 3D world.
* __2023__: New parser/engine created for the 2004 game content to run via Discord through a bot.

## Navigating the codebase

* [Engine Documentation](docs)
* [Historical 2003 Code](old)
* [Modern Code](src)
* [Lore Encyclopaedia](resource/lore)

## Software dependencies

The following dependencies are required by the current CMake build. Development headers and linkable libraries must be available, not just runtime packages.

| Dependency | Purpose |
| --- | --- |
| CMake 3.16 or later | Build configuration |
| C and C++20 toolchain | Bundled C sources and coroutine-based C++ engine; Clang is the current development toolchain |
| mold | Linker selected by CMake |
| [D++ (DPP)](https://github.com/brainboxdotcc/DPP) | Discord API, built with coroutine support (`DPP_CORO=ON`) |
| OpenSSL (`ssl`, `crypto`) | TLS and cryptography |
| fmt and spdlog | Formatting and logging; spdlog must use a compatible external fmt library |
| zlib | Compression |
| PCRE (`pcre`, not PCRE2) | Regular expressions |
| sentry-native (`sentry`) | Error reporting |
| Drogon and Trantor | Standalone web service and networking |
| JsonCpp | JSON support for the web service dependencies |
| libuuid | UUID support |
| Platform thread and dynamic loading libraries | Threading and dynamic loading |

Duktape is bundled in `src/js` and compiled as part of the engine; a separate Duktape installation is not required.

The current build expects JsonCpp headers under `/usr/include/jsoncpp` and searches `/usr/local/lib` for libraries. The post-build script `sentry-symbols.sh` uploads debug symbols using `sentry-cli` on the production host; other hosts skip this upload. The example launch command below uses GNU Screen, which is not a compilation dependency.

A compatible MySQL or MariaDB server supporting the SQL used by the engine, including `JSON_TABLE()` and transactional InnoDB tables, is required at runtime, accessible over its Unix socket or via TCP. The engine implements the MySQL wire protocol itself; Connector/C is not needed. The separate administration application requires its own PHP and Laravel dependencies.

## Database migrations and generated resources

From the Laravel administration application's root directory, run:

```bash
php artisan migrate
php artisan app:upload-sprites
```

The migrations install the database schema and required stored procedures, including `ssod_save_player` and `ssod_save_player_transfer`. These procedures perform atomic player saves, inventory replacement and asset transfers. The bot cannot operate correctly without them. Importing an old database schema alone is insufficient.

The sprite command uploads application emojis to Discord and generates `include/gen/emoji.h` for the corresponding Discord application. Ensure the generated header is available in the engine source tree before configuring CMake. The emoji IDs are application-specific.

For production updates, run the required migrations before deploying the new bot binary. Once a stored procedure has been deployed to production, changes should be introduced under a new versioned procedure name, leaving the previous version available until the old binary is no longer in use and the rollback window has passed. This allows migrations and bot restarts to occur independently.

## Compilation

With the dependencies and generated header in place, configure and build from the engine repository root:

```bash
mkdir build
cd build
cmake ..
cmake --build .
```

Use a C++20 compiler with working coroutine support. A compiler's advertised C++20 support alone does not guarantee that it can compile the engine successfully.

## Configuring the bot

Create a `config.json` in the directory above the build directory. The following is a minimal illustrative configuration, not a complete production configuration. Additional settings depend on the services enabled in the deployment.

__NOTE__: It is __EXTREMELY IMPORTANT__ to create secure IV/key values for the encryption. This is used to encrypt the state content sent to the user, and if an insecure configuration is placed into the config file here, it may allow selfbots and malicious users to tamper with game state. Keep these values secure and keep them secret as your token, for the protection of the bot!

```json
{
	"token": "token goes here",
	"log": "log path goes here",
	"shards": 1,
	"database": {
		"host": "localhost",
		"username": "mysql username",
		"password": "mysql password",
		"database": "mysql database",
		"port": 3306,
		"socket": ""
	},
	"encryption": {
		"iv": "16 character AES256 IV",
		"key": "32 character AES256 symmetric key"
	},
	"botlists": {
		"top.gg": {
			"token": "top.gg bot list token"
		},
		"other compatible bot list": {
			"token": "their token..."
		}
	}
}

```

## Starting the bot

Once the database, game data, generated resources and configuration are in place, the existing launch script can be used from the repository root:

```bash
screen -dmS ssod ./run.sh
```

The script runs the bot from the build directory and restarts it if it exits. It does not run migrations or provision the database.
