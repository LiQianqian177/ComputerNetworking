Checkpoint 0 Writeup
====================

My name: 李倩倩

My StudentID: 23302010085

I would like to credit/thank these classmates for their help: deepseek，感谢它与我一同完成了这次实验，尤其是各种配环境和测试方面

This lab took me about 4 hours to do. I [did/did not] attend the lab session.

My secret code from section 2.1 was: 352022

I was surprised by or edified to learn that: 大致了解了如何实现一个基本的http客户端，如何使用tcp套接字来获取网页内容。
在实现ByteStream的过程中，对“可靠字节流”有了更深入的了解。哪怕是一个容量1字节的流，理论上仍然可以做到传输TB级别的数据。

Describe ByteStream implementation. 
结构上，使用了一个std::string作为缓冲区，加上了一些用来表示状态的变量。
实现方法上，根据byte_stream.cc中的的结构，填充了每一个函数。push() 方法将数据追加到 buffer_ 末尾，但不超过可用容量。pop() 方法从 buffer_ 开头移除数据。通过组合 closed_ 和 buffer_.empty() 判断流是否结束。

Describe benefits and weaknesses of your design compared with
alternatives -- perhaps in terms of simplicity/complexity, risk of
bugs, asymptotic performance, empirical performance, required
implementation time and difficulty, and other factors. Include any
measurements if applicable.
基于std::string的实现具有简单性和很好的可维护性，降低了出bug的风险，代码简洁，方便在后续过程中修改与扩展。也能满足课程需求。

- Optional: I had unexpected difficulty with: [describe]

- Optional: I think you could make this lab better by: [describe]

- Optional: I'm not sure about: [describe]

- Optional: I contributed a new test case that catches a plausible bug
  not otherwise caught: [provide Pull Request URL]