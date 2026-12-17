# 从观测到预测

在一维运动中，$x_t$ 表示位置，\(v_t\) 表示速度。==连续观测可以降低估计误差==，但不能消除系统性偏差。[^noise]

## 状态更新

设步长为 $\Delta t$，初值为 $\mathbf{x}_0 \sim \mathcal{N}(\mu_0,P_0)$。下面的递推同时更新位置和速度。

$$
\begin{aligned}
\mathbf{x}_t &=
\underbrace{\begin{bmatrix}1&\Delta t\\0&1\end{bmatrix}}_{F}
\begin{bmatrix}x_{t-1}\\v_{t-1}\end{bmatrix}
+ \begin{bmatrix}\tfrac12\Delta t^2\\\Delta t\end{bmatrix} a_t,\\[6pt]
P_t &= F P_{t-1} F^{\mathsf T} + Q_t.
\end{aligned}
$$

## 观测处理流程

```mermaid
flowchart LR
    A[读取数据] --> B{观测有效？}
    B -->|是| C[融合观测]
    B -->|否| D[保留预测]
    C --> E[输出状态]
    D --> E
```

| 变量 | 含义 | 示例 |
| :--- | :--- | ---: |
| $\Delta t$ | 采样间隔 | 0.1 s |
| $a_t$ | 加速度 | 2 m/s² |

[^noise]: 独立且同分布的零均值噪声取平均后，方差随样本数增加而减小。

## 分段模型与积分

\[
f(x)=\begin{cases}
e^{-x^2/2}, & x\geq 0,\\
0, & x<0.
\end{cases}
\qquad
\int_{-\infty}^{+\infty}e^{-x^2/2}\,\mathrm{d}x=\sqrt{2\pi}
\]

```python
from dataclasses import dataclass

@dataclass
class State:
    position: float
    velocity: float

def predict(s: State, a: float, dt: float) -> State:
    """用匀加速模型预测下一时刻的状态。"""
    x = s.position + s.velocity * dt + 0.5 * a * dt**2
    return State(x, s.velocity + a * dt)
```

## 消息时序

```mermaid
sequenceDiagram
    participant S as 传感器
    participant F as 滤波器
    participant A as 应用
    S->>F: 输入观测
    F->>F: 计算残差
    F-->>A: 发送估计值
```

- [x] 检查采样频率
- [ ] 对比不同噪声参数

> [!TIP]
> 用 `Ctrl + F` 搜索“观测”，或通过左侧目录跳转到[状态更新](#状态更新)。
