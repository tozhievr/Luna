/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Strategy;

export namespace luna::skarn
{
    // Training is kept outside LowerDriver. The compiler only reads a frozen
    // snapshot. Four features match the counts collected by CostModel.
    struct OnlineRidge
    {
        double gram[16]{};
        double rhs[4]{};
        Word samples = 0;

        auto Observe(const Features& x, unsigned measured, unsigned analytic, unsigned weight = 1) noexcept -> bool
        {
            if (!weight || weight > 4096 || measured > 1000000 || analytic > 1000000) return false;
            for (unsigned i = 0; i < 4; ++i)
                if (x.count[i] > 65536) return false;
            double residual = static_cast<double>(measured) - static_cast<double>(analytic);
            for (unsigned i = 0; i < 4; ++i)
            {
                double w = static_cast<double>(weight) * x.count[i];
                rhs[i] = rhs[i] * 0.99609375 + residual * w;
                for (unsigned j = 0; j < 4; ++j)
                {
                    unsigned k = i * 4 + j;
                    gram[k] = gram[k] * 0.99609375 + w * x.count[j];
                }
            }
            ++samples;
            return true;
        }

        auto Freeze() const noexcept -> Snapshot
        {
            Snapshot result{};
            if (!samples) return result;
            // Solve the regularized normal equations. The diagonal prior
            // keeps the system positive definite even for sparse features.
            double a[20]{};
            for (unsigned i = 0; i < 4; ++i)
            {
                for (unsigned j = 0; j < 4; ++j) a[i * 5 + j] = gram[i * 4 + j];
                a[i * 5 + i] += 1.0;
                a[i * 5 + 4] = rhs[i];
            }
            for (unsigned i = 0; i < 4; ++i)
            {
                double pivot = a[i * 5 + i];
                if (!(pivot > 0.0)) return Snapshot{};
                for (unsigned j = i; j < 5; ++j) a[i * 5 + j] /= pivot;
                for (unsigned k = 0; k < 4; ++k)
                {
                    if (k == i) continue;
                    double factor = a[k * 5 + i];
                    for (unsigned j = i; j < 5; ++j)
                        a[k * 5 + j] -= factor * a[i * 5 + j];
                }
            }
            for (unsigned i = 0; i < 4; ++i)
            {
                double w = a[i * 5 + 4] * 256.0;
                if (!(w >= -4096.0 && w <= 4096.0)) return Snapshot{};
                result.weight[i] = static_cast<int>(w);
            }
            result.samples = samples;
            return result;
        }
    };
}
