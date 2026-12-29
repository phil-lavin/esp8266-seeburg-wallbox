<?php

namespace Phil\JukeboxApi;

class TrackList
{
    private array $tracks;

    public function __construct(string $file)
    {
        $contents = file_get_contents($file);

        if ($contents === false) {
            throw new \RuntimeException("Could not read file: {$file}");
        }

        $tracks = json_decode($contents, true);

        if (!is_array($tracks)) {
            throw new \RuntimeException("Invalid JSON in file: {$file}");
        }

        $this->tracks = $tracks;
    }

    public function getSpotifyId(string $trackNumber): string
    {
        if (!isset($this->tracks[$trackNumber])) {
            throw new \InvalidArgumentException("Track not found: {$trackNumber}");
        }

        return $this->tracks[$trackNumber]["spotifyId"];
    }
}
