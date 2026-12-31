/*
    NextOS - WebContent · process mailbox operations
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export namespace next::abi::web
{
    // These numbers are stable across Ray releases. The retired one-shot
    // rendering and fragment commands (3 through 8) stay unassigned.
    inline constexpr unsigned Submit = 0;
    inline constexpr unsigned Poll = 1;
    inline constexpr unsigned Cancel = 2;
    inline constexpr unsigned OpenPage = 9;
    inline constexpr unsigned Send = 10;
    inline constexpr unsigned Receive = 11;
    inline constexpr unsigned Resize = 12;

    // Worker descriptor 3 returns a single pressure level on read. Its
    // write side remains the page reply. No system load or peer usage is
    // disclosed to a document, and older kernels reject the optional read.
    inline constexpr unsigned Mailbox = 3;
    enum class Pressure : unsigned { Normal, Warning, Critical };

    // Private x86-64 worker calls. The kernel accepts these only from
    // document workers and never grants PROT_EXEC to a general mapping.
    inline constexpr unsigned ReserveCode = 0x4a5301;
    inline constexpr unsigned PublishCode = 0x4a5302;
    inline constexpr unsigned CodeBytes = 16u << 20;
    inline constexpr unsigned CodeChunk = 64u << 10;

    inline constexpr unsigned ScriptLimit = 4096;
    inline constexpr unsigned PageLimit = 128u << 10;
    inline constexpr unsigned MaxDimension = 4096;
    inline constexpr unsigned MaxPixels = 4u << 20;

    inline constexpr bool Viewport(unsigned Width, unsigned Height) noexcept
    {
        return Width && Height && Width <= MaxDimension && Height <= MaxDimension &&
            Width * Height <= MaxPixels;
    }
}
