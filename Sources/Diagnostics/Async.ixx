/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Diagnostics.Queue;
import pal.task;

export namespace luna::diag
{
    // The queue and sink are exclusively borrowed until join().
    template <class Sink>
    using AsyncDrain = pal::drain_task<TextQueue, Sink>;
}
