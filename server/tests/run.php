<?php

// Tests for the jukebox server: php tests/run.php
// Nothing here plays music. SonosGroup is tested against a fake speaker, and the end-to-end tests
// run a copy of the server with a speaker name that doesn't exist.

// Always test this tree's classes, even if vendor/ is a symlink to another checkout's
$loader = require __DIR__ . "/../vendor/autoload.php";
$loader->addPsr4("Phil\\JukeboxApi\\", __DIR__ . "/../src", true);

use duncan3dc\Sonos\Tracks\Spotify;
use Phil\JukeboxApi\CommandAuth;
use Phil\JukeboxApi\SonosGroup;
use Phil\JukeboxApi\TrackList;
use Psr\Log\NullLogger;

$failures = 0;
$current = "";

function check(bool $ok, string $what): void
{
    global $failures, $current;
    if (!$ok) {
        $failures++;
        echo "  FAIL: {$what}\n";
    }
}

function test(string $name, callable $fn): void
{
    global $failures, $current;
    $before = $failures;
    $current = $name;
    try {
        $fn();
    } catch (\Throwable $e) {
        $failures++;
        echo "  FAIL: threw " . get_class($e) . ": " . $e->getMessage() . "\n";
    }
    printf("%-50s %s\n", $name, $failures === $before ? "ok" : "FAIL");
}

function throws(callable $fn, string $class): bool
{
    try {
        $fn();
    } catch (\Throwable $e) {
        return $e instanceof $class;
    }
    return false;
}

function tempDir(): string
{
    $dir = sys_get_temp_dir() . "/jukebox-test-" . bin2hex(random_bytes(4));
    mkdir($dir);
    return $dir;
}

// ---------- CommandAuth ----------

$key = "6b65792d666f722d74657374696e67";
$nonce = "00112233445566778899aabbccddeeff";

test("signature matches HMAC-SHA256 of nonce + newline + command", function () use ($key, $nonce) {
    // Computed independently: printf '%s\n%s' NONCE play:B7 | openssl dgst -sha256 -hmac KEY
    check(CommandAuth::sign($key, $nonce, "play:B7") === "378534777844fc1b2286517b5cc58cdb18ae8ee95d49101379c95189d605f39f",
        "known signature");
});

test("correctly signed command is accepted", function () use ($key, $nonce) {
    $line = "play:B7 " . CommandAuth::sign($key, $nonce, "play:B7");
    check(CommandAuth::verify($key, $nonce, $line) === "play:B7", "lowercase hex");
    check(CommandAuth::verify($key, $nonce, strtoupper("play:b7 ") . strtoupper(CommandAuth::sign($key, $nonce, "PLAY:B7"))) === "PLAY:B7",
        "uppercase hex, as the ESP8266 sends");
});

test("commands containing spaces are signed whole", function () use ($key, $nonce) {
    $command = "debug:1 edges 0L 76L 76H";
    check(CommandAuth::verify($key, $nonce, $command . " " . CommandAuth::sign($key, $nonce, $command)) === $command, "debug line");
});

test("unsigned, tampered or wrongly signed commands are rejected", function () use ($key, $nonce) {
    $good = CommandAuth::sign($key, $nonce, "play:B7");
    $cases = [
        "no signature" => "play:B7",
        "signature only" => $good,
        "different command" => "play:B8 {$good}",
        "wrong key" => "play:B7 " . CommandAuth::sign("other-key", $nonce, "play:B7"),
        "other nonce (replay)" => "play:B7 " . CommandAuth::sign($key, "ffeeddccbbaa99887766554433221100", "play:B7"),
        "truncated signature" => "play:B7 " . substr($good, 0, 63),
        "extra character" => "play:B7 {$good}0",
        "not hex" => "play:B7 " . str_repeat("g", 64),
        "two spaces" => "play:B7  {$good}",
    ];
    foreach ($cases as $what => $line) {
        check(CommandAuth::verify($key, $nonce, $line) === null, $what);
    }
});

test("empty key or nonce never verifies", function () use ($key, $nonce) {
    check(CommandAuth::verify("", $nonce, "play:B7 " . CommandAuth::sign("", $nonce, "play:B7")) === null, "empty key");
    check(CommandAuth::verify($key, "", "play:B7 " . CommandAuth::sign($key, "", "play:B7")) === null, "empty nonce");
});

test("nonces are 128-bit and unique", function () {
    $seen = [];
    for ($i = 0; $i < 1000; $i++) {
        $n = CommandAuth::newNonce();
        check(preg_match('/^[0-9a-f]{32}$/', $n) === 1, "format of {$n}");
        $seen[$n] = true;
    }
    check(count($seen) === 1000, "1000 distinct nonces");
});

// ---------- TrackList ----------

test("track list lookups", function () {
    $dir = tempDir();
    file_put_contents("{$dir}/t.json", json_encode(["B7" => ["spotifyId" => "abc", "title" => "T", "artist" => "A"]]));
    $list = new TrackList("{$dir}/t.json");
    check($list->getSpotifyId("B7") === "abc", "known track");
    check(throws(fn() => $list->getSpotifyId("C1"), \InvalidArgumentException::class), "unknown track throws");
    file_put_contents("{$dir}/bad.json", "{not json");
    check(throws(fn() => new TrackList("{$dir}/bad.json"), \RuntimeException::class), "invalid JSON throws");
    check(throws(fn() => @new TrackList("{$dir}/missing.json"), \RuntimeException::class), "missing file throws");
});

test("config/tracklist.json covers A1 to K0, no I", function () {
    $tracks = json_decode(file_get_contents(__DIR__ . "/../config/tracklist.json"), true);
    $expected = [];
    foreach (str_split("ABCDEFGHJK") as $letter) {
        foreach (str_split("1234567890") as $number) {
            $expected[] = "{$letter}{$number}";
        }
    }
    $keys = array_keys($tracks);
    sort($keys);
    sort($expected);
    check($keys === $expected, "exactly the 100 selections");
    foreach ($tracks as $code => $track) {
        check(preg_match('/^[0-9A-Za-z]{22}$/', $track["spotifyId"] ?? "") === 1, "{$code} has a Spotify track ID");
        check(($track["title"] ?? "") !== "" && ($track["artist"] ?? "") !== "", "{$code} has a title and artist");
    }
});

// ---------- SonosGroup, against a fake speaker ----------

class FakeQueue
{
    public array $calls = [];
    public function clear() { $this->calls[] = "clear"; return $this; }
    public function addTrack($track) { $this->calls[] = "add:" . $track->getUri(); return $this; }
}

class FakeController
{
    public array $calls = [];
    public FakeQueue $queue;
    public function __construct(public bool $usingQueue, public string $state) { $this->queue = new FakeQueue(); }
    public function getQueue() { return $this->queue; }
    public function isUsingQueue(): bool { return $this->usingQueue; }
    public function getStateName(): string { return $this->state; }
    public function useQueue() { $this->calls[] = "useQueue"; return $this; }
    public function play() { $this->calls[] = "play"; return $this; }
}

class TestSonosGroup extends SonosGroup
{
    public function __construct(public FakeController $fake) { parent::__construct("Test Room", new NullLogger()); }
    protected function getController() { return $this->fake; }
}

function playOn(bool $usingQueue, string $state): FakeController
{
    $group = new TestSonosGroup(new FakeController($usingQueue, $state));
    $group->playFromSpotify("0jWgAnTrNZmOGmqgvHhZEm");
    return $group->fake;
}

$add = "add:" . (new Spotify("0jWgAnTrNZmOGmqgvHhZEm"))->getUri();

test("playing queue: track is queued after it", function () use ($add) {
    $c = playOn(true, "PLAYING");
    check($c->queue->calls === [$add], "queue: " . implode(", ", $c->queue->calls));
    check($c->calls === ["play"], "speaker: " . implode(", ", $c->calls));
});

test("paused or stopped queue: cleared and played now", function () use ($add) {
    foreach (["PAUSED_PLAYBACK", "STOPPED"] as $state) {
        $c = playOn(true, $state);
        check($c->queue->calls === ["clear", $add], "{$state} queue: " . implode(", ", $c->queue->calls));
        check($c->calls === ["play"], "{$state} speaker: " . implode(", ", $c->calls));
    }
});

test("other source (TV, AirPlay): cleared, switched to queue", function () use ($add) {
    foreach (["PLAYING", "STOPPED"] as $state) {
        $c = playOn(false, $state);
        check($c->queue->calls === ["clear", $add], "{$state} queue: " . implode(", ", $c->queue->calls));
        check($c->calls === ["useQueue", "play"], "{$state} speaker: " . implode(", ", $c->calls));
    }
});

test("track is queued as a Spotify track URI", function () use ($add) {
    check(str_contains(urldecode($add), "spotify:track:0jWgAnTrNZmOGmqgvHhZEm"), $add);
});

// ---------- the server, end to end ----------

// A copy of the server with a test key, a one-track list and a speaker that doesn't exist
function startServer(?string $key): array
{
    $dir = tempDir();
    mkdir("{$dir}/src");
    mkdir("{$dir}/config");
    foreach (glob(__DIR__ . "/../src/*.php") as $file) {
        copy($file, "{$dir}/src/" . basename($file));
    }
    $app = file_get_contents("{$dir}/src/app.php");
    $app = str_replace('$speaker = "Living Room";', '$speaker = "No Such Test Room";', $app, $count);
    check($count === 1, "test server uses a speaker that doesn't exist");
    file_put_contents("{$dir}/src/app.php", $app);
    // The real dependencies, but the copy's own classes
    mkdir("{$dir}/vendor");
    file_put_contents("{$dir}/vendor/autoload.php", '<?php $loader = require ' . var_export(realpath(__DIR__ . "/../vendor/autoload.php"), true)
        . '; $loader->addPsr4("Phil\\\\JukeboxApi\\\\", __DIR__ . "/../src", true); return $loader;');
    file_put_contents("{$dir}/config/tracklist.json", json_encode(["B7" => ["spotifyId" => "0jWgAnTrNZmOGmqgvHhZEm", "title" => "T", "artist" => "A"]]));
    if ($key !== null) {
        file_put_contents("{$dir}/config/hmac.key", "{$key}\n");
    }

    $port = random_int(20000, 60000);
    $proc = proc_open([PHP_BINARY, "{$dir}/src/app.php"], [1 => ["pipe", "w"], 2 => ["pipe", "w"]], $pipes, null,
        array_merge(getenv(), ["JUKEBOX_PORT" => (string)$port]));
    stream_set_blocking($pipes[1], false);
    $log = "";
    for ($i = 0; $i < 100 && !str_contains($log, "listening") && proc_get_status($proc)["running"]; $i++) {
        usleep(50000);
        $log .= stream_get_contents($pipes[1]);
    }
    return ["proc" => $proc, "pipes" => $pipes, "port" => $port, "log" => $log];
}

function stopServer(array $server): string
{
    $log = $server["log"] . stream_get_contents($server["pipes"][1]);
    proc_terminate($server["proc"]);
    proc_close($server["proc"]);
    return $log;
}

// Connect and return [connection, nonce]
function connectTo(array $server): array
{
    $conn = stream_socket_client("tcp://127.0.0.1:{$server["port"]}", $errno, $errstr, 5);
    stream_set_timeout($conn, 5);
    $greeting = trim((string)fgets($conn));
    check(preg_match('/^nonce:[0-9a-f]{32}$/', $greeting) === 1, "greeting {$greeting}");
    return [$conn, substr($greeting, 6)];
}

function exchange($conn, string $line): string
{
    fwrite($conn, "{$line}\n");
    $reply = trim((string)fgets($conn));
    fclose($conn);
    return $reply;
}

test("server refuses to start without a real key", function () {
    // No key file, an empty one, and the placeholder from config/hmac.key.example
    foreach ([null, "", trim(file_get_contents(__DIR__ . "/../config/hmac.key.example"))] as $key) {
        $what = $key === null ? "no key file" : "key " . var_export($key, true);
        $server = startServer($key);
        for ($i = 0; $i < 100 && proc_get_status($server["proc"])["running"]; $i++) {
            usleep(50000);
        }
        $status = proc_get_status($server["proc"]);
        $log = stopServer($server);
        check(!$status["running"] && $status["exitcode"] === 1, "{$what}: exits with status 1");
        check(str_contains($log, "No HMAC key"), "{$what}: logs why");
    }
});

test("server: signed commands accepted, others rejected", function () use ($key) {
    $server = startServer($key);
    check(str_contains($server["log"], "listening"), "server started");

    [$c, $n] = connectTo($server);
    check(exchange($c, "debug:hello " . CommandAuth::sign($key, $n, "debug:hello")) === "ERROR: Unknown command", "signed non-play command");

    [$c, $n] = connectTo($server);
    check(exchange($c, "play:I1 " . CommandAuth::sign($key, $n, "play:I1")) === "ERROR: Track not found: I1", "signed play of a missing track");

    [$c, $n] = connectTo($server);
    check(exchange($c, "play:B7") === "ERROR: Bad signature", "unsigned play");

    [$c, $n] = connectTo($server);
    check(exchange($c, "play:B7 " . CommandAuth::sign("wrong", $n, "play:B7")) === "ERROR: Bad signature", "wrong key");

    // A command recorded from one connection doesn't work on another
    [$c1, $n1] = connectTo($server);
    $recorded = "play:B7 " . CommandAuth::sign($key, $n1, "play:B7");
    fclose($c1);
    [$c2, $n2] = connectTo($server);
    check($n1 !== $n2, "each connection gets a new nonce");
    check(exchange($c2, $recorded) === "ERROR: Bad signature", "replayed command");

    // Last, because the server then tries (and fails) to find the speaker
    [$c, $n] = connectTo($server);
    check(exchange($c, "play:B7 " . strtoupper(CommandAuth::sign($key, $n, "play:B7"))) === "OK: Playing track B7", "signed play, uppercase hex");

    $log = stopServer($server);
    check(substr_count($log, "Rejected unsigned or badly signed command") === 3, "rejections logged");
    check(str_contains($log, "Received command: play:B7"), "accepted play logged");
    check(preg_match('/Received command: .*[0-9a-fA-F]{64}/', $log) === 0, "signatures aren't logged as part of accepted commands");
});

echo $failures === 0 ? "all tests pass\n" : "{$failures} FAILED\n";
exit($failures === 0 ? 0 : 1);
