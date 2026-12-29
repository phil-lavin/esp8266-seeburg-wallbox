<?php

namespace Phil\JukeboxApi;

/**
 * Commands from the wallbox are signed: "<command> <signature>", the signature being the hex
 * HMAC-SHA256(key, nonce + "\n" + command). The server sends a single-use nonce on each
 * connection, so only holders of the key can send commands and a recorded one can't be replayed.
 */
class CommandAuth
{
    public static function newNonce(): string
    {
        return bin2hex(random_bytes(16));
    }

    public static function sign(string $key, string $nonce, string $command): string
    {
        return hash_hmac("sha256", "{$nonce}\n{$command}", $key);
    }

    /**
     * Returns the command if $line is correctly signed for this nonce, otherwise null.
     * Accepts either case of hex: the ESP8266 sends uppercase.
     */
    public static function verify(string $key, string $nonce, string $line): ?string
    {
        if ($key === "" || $nonce === "" || !preg_match('/^(.+) ([0-9a-fA-F]{64})$/', $line, $matches)) {
            return null;
        }

        return hash_equals(self::sign($key, $nonce, $matches[1]), strtolower($matches[2])) ? $matches[1] : null;
    }
}
