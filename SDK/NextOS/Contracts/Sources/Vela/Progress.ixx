/*
    NextOS - Vela direct calls
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export namespace next::vela
{
    using Progress = void (*)() noexcept;

    // Optional transient state for synchronous direct calls. The callback
    // belongs to the caller, lives only for this call and is never read
    // from the encoded image, archive or any persisted input.
    struct DirectProgress
    {
        unsigned Size = sizeof(DirectProgress);
        unsigned Version = 1;
        Progress Step{};
    };

    // The optional version two envelope carries transient per-call state.
    // A cancellation never transfers a partial result to the consumer.
    struct WorkControl
    {
        unsigned Size = sizeof(WorkControl);
        unsigned Version = 2;
        Progress Step{};
        void* Context{};
        bool (*StopRequested)(void*) noexcept {};
        bool Interrupted{};

        bool Checkpoint() noexcept
        {
            if (Interrupted) return false;
            if (Step) Step();
            Interrupted = StopRequested && StopRequested(Context);
            return !Interrupted;
        }
    };

    struct ProgressView
    {
        Progress Step{};
        WorkControl* Work{};

        bool Advance() const noexcept
        {
            if (Work) return Work->Checkpoint();
            if (Step) Step();
            return true;
        }
    };
}
