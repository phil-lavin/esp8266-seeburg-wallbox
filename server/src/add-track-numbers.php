<?php

$file = file_get_contents(__DIR__ . "/../config/tracklist-orig.json");
$json = json_decode($file, true);

// Sort by artitst, then title
// Ensure lower case for sorting
usort($json, function ($a, $b) {
    $artistComparison = strcmp(strtolower($a["artist"]), strtolower($b["artist"]));
    if ($artistComparison === 0) {
        return strcmp(strtolower($a["title"]), strtolower($b["title"]));
    }
    return $artistComparison;
});

// Jukebox letters and numbers
$letters = 'ABCDEFGHJK';
$numbers = '1234567890';

$i = $j = 0;

$keyed = [];

foreach ($json as $item) {
    $key = $letters[$i] . $numbers[$j];
    $keyed[$key] = $item;

    $j++;
    if ($j >= strlen($numbers)) {
        $j = 0;
        $i++;
    }

    if ($i >= strlen($letters) && $j > 0) {
        break;
    }
}

echo json_encode($keyed, JSON_PRETTY_PRINT);