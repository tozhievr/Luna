/*
    NextOS - Pascal driver health codes
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi
{
    // NDS persists these reason codes with the pascal-queue stage.
    enum class PascalQueueStop : u32
    {
        None = 0,
        TopTable = 1,
        TopChanged = 2,
        TopShape = 3,
        NoCopy = 4,
        NoPrivateList = 5,
        Registers = 6,
        Channels = 7,
        Pusher = 8,
        Foreign = 9,
        Suspended = 10,
        LaunchError = 11,
        Invalidate = 12,
        Bind = 13,
        Publish = 14,
        Fence = 15,
        Detach = 16,
        Identity = 17,
        Layout = 18,
        Bus = 19,
        Queue = 20,
        Preempt = 21
    };
}
