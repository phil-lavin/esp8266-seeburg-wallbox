<?php

// Config
$speaker = "Living Room"; // The name of the speaker to control

require_once __DIR__ . "/../vendor/autoload.php";

use Monolog\Logger;
use Monolog\Handler\StreamHandler;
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

// Set up Sonos
try {
    $group = new SonosGroup($speaker, $logger);
} catch (\Exception $e) {
    $logger->error("Could not find the {$speaker} speaker");
    exit(1);
}

// Start TCP server
$server = stream_socket_server("tcp://0.0.0.0:8080", $errno, $errstr);

if (!$server) {
    $logger->error("Could not start server: {$errstr} ({$errno})");
    exit(1);
}

$logger->info("Server listening on port 8080");

$clients = [];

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
        }
        unset($read[array_search($server, $read)]);
    }

    // Handle data from existing connections
    foreach ($read as $conn) {
        $line = fgets($conn);

        if ($line === false || $line === "") {
            fclose($conn);
            $clients = array_values(array_filter($clients, fn($c) => $c !== $conn));
            $logger->info("Connection closed");
            continue;
        }

        $line = trim($line);

        if ($line === "") {
            continue;
        }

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

            fclose($conn);
            $clients = array_values(array_filter($clients, fn($c) => $c !== $conn));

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
            fclose($conn);
            $clients = array_values(array_filter($clients, fn($c) => $c !== $conn));
        }
    }
}