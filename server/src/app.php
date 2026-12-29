<?php

// Config
$speaker = "Living Room"; // The name of the speaker to control

require_once __DIR__ . "/../vendor/autoload.php";

use Monolog\Logger;
use Monolog\Handler\StreamHandler;
use Phil\JukeboxApi\CommandAuth;
use Phil\JukeboxApi\SonosGroup;

// Set up logger
$logDir = __DIR__ . "/../logs";
if (!is_dir($logDir)) {
    mkdir($logDir, 0755, true);
}

$logger = new Logger("jukebox-api");
// Log to stdout which will be captured by journald
$logger->pushHandler(new StreamHandler("php://stdout", Logger::DEBUG));

// Set up track list
try {
    $trackList = new \Phil\JukeboxApi\TrackList(__DIR__ . "/../config/tracklist.json");
} catch (\Exception $e) {
    $logger->error("Could not load track list: " . $e->getMessage());
    exit(1);
}

// Shared key the wallbox signs its commands with
$keyFile = __DIR__ . "/../config/hmac.key";
$key = is_readable($keyFile) ? trim(file_get_contents($keyFile)) : "";
if ($key === "" || $key === "changeme") {
    $logger->error("No HMAC key in {$keyFile}. Make one with: openssl rand -hex 32 > config/hmac.key");
    exit(1);
}

// Set up Sonos
try {
    $group = new SonosGroup($speaker, $logger);
} catch (\Exception $e) {
    $logger->error("Could not find the {$speaker} speaker");
    exit(1);
}

// Start TCP server
$port = getenv("JUKEBOX_PORT") ?: 8080; // Overridable so the tests can run alongside the real server
$server = stream_socket_server("tcp://0.0.0.0:{$port}", $errno, $errstr);

if (!$server) {
    $logger->error("Could not start server: {$errstr} ({$errno})");
    exit(1);
}

$logger->info("Server listening on port {$port}");

$clients = [];
$nonces = []; // The nonce sent to each open connection, by stream ID

$close = function ($conn) use (&$clients, &$nonces) {
    unset($nonces[(int)$conn]);
    fclose($conn);
    $clients = array_values(array_filter($clients, fn($c) => $c !== $conn));
};

while (true) {
    $read = array_merge([$server], $clients);
    $write = null;
    $except = null;

    if (stream_select($read, $write, $except, null) === false) {
        $logger->error("stream_select failed");
        break;
    }

    // New connection
    if (in_array($server, $read)) {
        $conn = stream_socket_accept($server, 0);
        if ($conn) {
            stream_set_blocking($conn, false);
            $clients[] = $conn;
            $logger->info("New connection from " . stream_socket_get_name($conn, true));

            // Each connection gets a single-use nonce to sign its command with, so a recorded
            // command can't be replayed
            $nonces[(int)$conn] = CommandAuth::newNonce();
            fwrite($conn, "nonce:{$nonces[(int)$conn]}\n");
        }
        unset($read[array_search($server, $read)]);
    }

    // Handle data from existing connections
    foreach ($read as $conn) {
        $line = fgets($conn);

        if ($line === false || $line === "") {
            $close($conn);
            $logger->info("Connection closed");
            continue;
        }

        $line = trim($line);

        if ($line === "") {
            continue;
        }

        $command = CommandAuth::verify($key, $nonces[(int)$conn] ?? "", $line);
        if ($command === null) {
            $logger->error("Rejected unsigned or badly signed command: {$line}");
            fwrite($conn, "ERROR: Bad signature\n");
            $close($conn);
            continue;
        }
        $line = $command;

        $logger->info("Received command: {$line}");

        if (preg_match('/^play:([A-K]\d)$/i', $line, $matches)) {
            $trackNumber = strtoupper($matches[1]);

            try {
                $spotifyId = $trackList->getSpotifyId($trackNumber);
                fwrite($conn, "OK: Playing track {$trackNumber}\n");
            } catch (\Exception $e) {
                $logger->error("Error looking up track {$trackNumber}: " . $e->getMessage());
                fwrite($conn, "ERROR: " . $e->getMessage() . "\n");
            }

            $close($conn);

            if (isset($spotifyId)) {
                try {
                    $group->playFromSpotify($spotifyId);
                } catch (\Exception $e) {
                    $logger->error("Error playing track {$trackNumber}: " . $e->getMessage());
                }
                unset($spotifyId);
            }
        } else {
            fwrite($conn, "ERROR: Unknown command\n");
            $close($conn);
        }
    }
}