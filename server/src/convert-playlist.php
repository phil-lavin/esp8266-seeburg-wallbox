<?php

$file = file_get_contents(__DIR__ . "/../config/playlist.json");
$playlist = json_decode($file, true);

$tracks = $playlist["props"]["pageProps"]["state"]["data"]["entity"]["trackList"];

$out = [];

foreach ($tracks as $track) {
    $split = explode(":", $track["uri"]);

    $out[] = [
        "spotifyId" => $split[2],
        "title" => $track["title"],
        "artist" => $track["subtitle"]
    ];
}

// Sort by artitst, then title
// Ensure lower case for sorting
usort($out, function ($a, $b) {
    $artistComparison = strcmp(strtolower($a["artist"]), strtolower($b["artist"]));
    if ($artistComparison === 0) {
        return strcmp(strtolower($a["title"]), strtolower($b["title"]));
    }
    return $artistComparison;
});

echo json_encode($out, JSON_PRETTY_PRINT);