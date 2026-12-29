<?php

require_once __DIR__ . "/../vendor/autoload.php";

use Phil\JukeboxApi\CommandAuth;

// Send a signed command to the jukebox server, the same way the wallbox does:
//   php scripts/send.php play:B7 [host]

$command = $argv[1] ?? null;
$host = $argv[2] ?? "127.0.0.1";

if ($command === null) {
    fwrite(STDERR, "usage: php scripts/send.php <command> [host]\n");
    exit(2);
}

$key = trim(file_get_contents(__DIR__ . "/../config/hmac.key"));

$conn = stream_socket_client("tcp://{$host}:8080", $errno, $errstr, 5);
if (!$conn) {
    fwrite(STDERR, "Could not connect: {$errstr}\n");
    exit(1);
}

$greeting = trim(fgets($conn));
if (!str_starts_with($greeting, "nonce:")) {
    fwrite(STDERR, "Unexpected greeting: {$greeting}\n");
    exit(1);
}
$nonce = substr($greeting, 6);

fwrite($conn, $command . " " . CommandAuth::sign($key, $nonce, $command) . "\n");
echo fgets($conn);
