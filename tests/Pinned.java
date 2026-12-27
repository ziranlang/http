import com.ziran.modules.Http;

public final class Pinned {
    public static void main(String[] args) {
        Http provider = new Http(null);
        for (String request : args) {
            System.out.println(provider.call(request));
        }
    }
}
