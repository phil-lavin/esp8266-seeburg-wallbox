<?php

namespace Phil\JukeboxApi;

use duncan3dc\Sonos\Network;
use duncan3dc\Sonos\Tracks\Spotify;
use Psr\Log\LoggerInterface;

class SonosGroup
{
    private string $room;
    private $logger;

    public function __construct(string $room, LoggerInterface $logger)
    {
        $this->room = $room;
        $this->logger = $logger;
    }

    // Protected so the tests can stand in a fake speaker
    protected function getController()
    {
        try {
            $sonos = new Network();
            return $sonos->getControllerByRoom($this->room);
        } catch (\Exception $e) {
            $this->logger->error("Could not find the {$this->room} speaker");
            throw $e;
        }
    }

    public function playFromSpotify(string $spotifyId): void
    {
        $controller = $this->getController();
        $queue = $controller->getQueue();

        // Only append if the queue itself is playing. A paused or stopped queue, or one left behind when
        // the speaker switched to TV, AirPlay or Spotify Connect (which still report PLAYING), is stale.
        $usingQueue = $controller->isUsingQueue();
        if (!$usingQueue || $controller->getStateName() != "PLAYING") {
            $queue->clear();
        }

        // Add the track to the queue
        $track = new Spotify($spotifyId);
        $queue->addTrack($track);

        if (!$usingQueue) {
            $controller->useQueue();
        }

        // Start playing
        $controller->play();

        $this->logger->info("Playing Spotify track {$spotifyId}");
    }
}
