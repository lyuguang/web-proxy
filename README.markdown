## How to run
1. There are need 2 terminal to test stage 1 to 3, and need 3 terminal to test stage 4 and 5.  
2. Because I wirte a http server to test stage 4 and 5.  
3. At the end of the telnet test, they are need **double \r\n**

- For stage 1-3  
  *Terminal 1*
  ```
  $ make
  $ ./proxy -s [stage] -p 8000
  ```
  *Terminal 2*
  ```
  $ telnet localhost 8000
  $ GET http://www.washington.edu/ HTTP/1.1
  $ Host: www.washington.edu

  ```

- For stage 4 and 5  
  *Terminal 1*
  ```
  $ sudo python3 test_server.py
  ```
  *Terminal 2*
  ```
  $ make
  $ ./proxy -s [stage] -p 8000
  ```
  *Terminal 3*
  ```
  $ telnet localhost 8000
  $ GET http://localhost/ HTTP/1.1 
  $ Host: localhost

  ```

---
### Other http test

1. http://www.washington.edu/
  ```
  telnet localhost 8000
  GET http://www.washington.edu/ HTTP/1.1
  Host: www.washington.edu

  ```

2. http://yimg.com/
  ```
  telnet localhost 8000
  GET http://yimg.com/ HTTP/1.1
  Host: yimg.com

  ```

3. http://www.faqs.org/faqs/
  ```
  telnet localhost 8000
  GET http://www.faqs.org/faqs/ HTTP/1.1
  Host: www.faqs.org

  ```

4. http://icio.us/
  ```
  telnet localhost 8000
  GET http://icio.us/ HTTP/1.1
  Host: icio.us

  ```

5. http://rs6.net/
  ```
  telnet localhost 8000
  GET http://rs6.net/ HTTP/1.1
  Host: rs6.net

  ```

6. http://www.wikidot.com/
  ```
  telnet localhost 8000
  GET http://www.wikidot.com/ HTTP/1.1
  Host: www.wikidot.com

  ```

7. http://www.videolan.org/
  ```
  telnet localhost 8000
  GET http://www.videolan.org/ HTTP/1.1
  Host: www.videolan.org

  ```

8. http://www.openoffice.org/
  ```
  telnet localhost 8000
  GET http://www.openoffice.org/ HTTP/1.1
  Host: www.openoffice.org

  ```

